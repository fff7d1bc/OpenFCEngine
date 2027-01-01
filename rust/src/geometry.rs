//! Fixed-point geometry for copied values. Each basis column is a local
//! axis expressed in world coordinates. Translations are in world units.
#![forbid(unsafe_code)]
use crate::records::Records;
use core::array::from_fn;

mod axes;
mod direction;
mod heading;
mod joint;
pub use axes::{attachment_axes, world_axes};
#[cfg(all(not(test), feature = "module-tests"))]
pub(crate) use direction::{ENTRIES, root_words};
pub use direction::{
    begin_roots, coarse_cross, cross, dot, end_roots, guidance, inverse_root, largest, normalize,
    smooth,
};
pub use heading::heading;
pub use joint::{Joint, Rig};

// The engine stores one quadrant of a 4096-step turn in unsigned
// halfwords. Reflect it and double each sample for 16.16 axes.
pub fn sincos(r: Records<'_>, phase: u16) -> (i32, i32) {
    const QUARTER: u32 = 0x48b8c8;
    let i = u32::from(phase & 1023);
    let s = 2 * i32::from(r.u16(QUARTER + 2 * i));
    let c = 2 * i32::from(r.u16(QUARTER + 2 * (1024 - i)));
    match (phase >> 10) & 3 {
        0 => (s, c),
        1 => (c, -s),
        2 => (-s, -c),
        _ => (-c, s),
    }
}

pub type Vec3 = [i32; 3];
pub type Basis = [Vec3; 3];

/// Flight and projectile motion drop two low bits of both operands
/// before multiplying. The intermediate product wraps at 32 bits.
pub fn coarse_step(origin: Vec3, direction: Vec3, amount: i32) -> Vec3 {
    from_fn(|i| {
        let delta = (direction[i] >> 2).wrapping_mul(amount >> 2) >> 12;
        origin[i].wrapping_add(delta)
    })
}

/// Keep the given forward axis. Only the side axis is normalized.
pub fn facing(r: Records<'_>, forward: Vec3, lateral: Vec3) -> Basis {
    let side = normalize(r, lateral);
    [side, coarse_cross(forward, side), forward]
}

/// Multiply by a signed 16.16 scale. Round each product down before
/// adding it to the next, including for negative fractions.
pub fn product(a: i32, b: i32) -> i32 {
    ((i64::from(a) * i64::from(b)) >> 16) as i32
}

/// Major-axis approximation used for contact gaps. A near-diagonal
/// vector switches formulas before computing the correction.
pub fn distance2(x: i32, y: i32) -> i32 {
    let (x, y) = (x.wrapping_abs(), y.wrapping_abs());
    let (large, small) = (x.max(y), x.min(y));
    let (major, delta) = if large >> 1 < small {
        let weighted = large.wrapping_mul(75).wrapping_add(small.wrapping_mul(106));
        (weighted >> 7, large.wrapping_sub(small))
    } else {
        (large, small)
    };
    major.wrapping_add((delta >> 2) - (delta >> 6))
}

/// Distance used by vehicle controls, projectiles and field effects.
/// The order affects decisions even when the last two axes are exchanged.
pub fn folded_length([x, y, z]: Vec3) -> i32 {
    distance2(distance2(x, y), z)
}

/// Direct three-axis approximation for blast and message ranges.
pub fn distance3(point: Vec3) -> i32 {
    let [x, y, z] = point.map(i32::wrapping_abs);
    let large = x.max(y);
    large
        .max(z)
        .wrapping_add(large.min(z).wrapping_add(x.min(y)) >> 2)
}

/// Restore 16 fractional bits before taking the integer square root.
pub fn root_q16(squared: u32) -> u32 {
    (u64::from(squared) << 16).isqrt() as u32
}

/// Planar motion uses the reciprocal of half the measured length.
/// Each square rounds down before the sum, so even a nonzero offset
/// can measure zero. Radial pushes still use the original offset in that case.
pub fn planar(point: [i32; 2]) -> (i32, [i32; 2]) {
    let [x, z] = point;
    let length = root_q16(product(x, x).wrapping_add(product(z, z)) as u32);
    let direction = if length < 2 {
        point
    } else {
        let factor = (0x8000_0000u32 / (length >> 1)) as i32;
        point.map(|component| product(component, factor))
    };
    (length as i32, direction)
}

/// Packed model vertices narrow to signed halfwords. The three
/// products wrap together before the single shift to the output scale.
fn packed_dot(basis: &Basis, point: Vec3, axis: usize, shift: u32) -> i32 {
    let mut dot = 0i32;
    for i in 0..3 {
        let component = i32::from(point[i] as i16);
        dot = dot.wrapping_add(component.wrapping_mul(basis[i][axis] >> shift));
    }
    dot >> 12
}

pub fn model_vector(basis: &Basis, direction: Vec3) -> Vec3 {
    from_fn(|axis| i32::from(packed_dot(basis, direction, axis, 4) as i16))
}

pub fn rotate(basis: &Basis, point: Vec3) -> Vec3 {
    from_fn(|axis| {
        product(basis[0][axis], point[0])
            .wrapping_add(product(basis[1][axis], point[1]))
            .wrapping_add(product(basis[2][axis], point[2]))
    })
}

pub fn transpose(basis: &Basis) -> Basis {
    from_fn(|column| from_fn(|row| basis[row][column]))
}

#[derive(Clone, Copy, Default)]
pub struct Pose {
    pub basis: Basis,
    pub origin: Vec3,
}

impl Pose {
    /// Local mesh batches reduce all matrix coefficients by four
    /// bits, including the translation, then store signed halfwords.
    pub fn packed_point(&self, point: Vec3) -> Vec3 {
        from_fn(|axis| {
            i32::from((packed_dot(&self.basis, point, axis, 4) + (self.origin[axis] >> 4)) as i16)
        })
    }

    pub fn model_point(&self, packed: Vec3) -> Vec3 {
        from_fn(|axis| packed_dot(&self.basis, packed, axis, 0).wrapping_add(self.origin[axis]))
    }

    pub fn point(&self, local: Vec3) -> Vec3 {
        let rotated = rotate(&self.basis, local);
        from_fn(|i| rotated[i].wrapping_add(self.origin[i]))
    }

    /// Compose a joint with its parent. The translation is applied once,
    /// after all three basis columns have been rotated.
    pub fn child(&self, local: Self) -> Self {
        Self {
            basis: local.basis.map(|column| rotate(&self.basis, column)),
            origin: self.point(local.origin),
        }
    }

    pub fn inverse(&self) -> Self {
        let basis = transpose(&self.basis);
        // Negating before rotation gives different low bits.
        let origin = rotate(&basis, self.origin).map(i32::wrapping_neg);
        Self { basis, origin }
    }

    pub fn relative_to(&self, reference: &Self) -> Self {
        let inverse = transpose(&reference.basis);
        let offset = from_fn(|i| self.origin[i].wrapping_sub(reference.origin[i]));
        Self {
            basis: self.basis.map(|column| rotate(&inverse, column)),
            origin: rotate(&inverse, offset),
        }
    }
}

/// Exercise quantization on signed halfwords, near multiples of 218,
/// at either signed word limit, and on a repeatable full-width sample.
#[cfg(test)]
pub fn scalar_samples() -> impl Iterator<Item = (i32, i32)> {
    let mut seed = 0x9ca4_f99au32;
    (0..=u16::MAX).flat_map(move |bits| {
        let n = i32::from(bits as i16);
        let i = i32::from(bits);
        seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
        [
            (n, 32767),
            (n * 218 - 1, -32768),
            (n * 218, 1),
            (n * 218 + 1, -1),
            (i32::MIN + i, n),
            (i32::MAX - i, n),
            (seed as i32, n),
        ]
    })
}

#[cfg(test)]
#[path = "geometry/tests.rs"]
mod limits;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn patrol_gap_and_blast_range_use_different_approximations() {
        let delta = [14668, 304, 77558];
        assert_eq!(folded_length(delta) - 8624, 72389);
        assert_eq!(distance3(delta) - 8624, 72677);
    }

    #[test]
    fn distance_switches_after_half_the_major_axis() {
        assert_eq!(distance2(16, -8), 18);
        assert_eq!(distance2(-9, 16), 17);
        assert_eq!(distance2(16, 16), 22);
        assert_eq!(distance2(i32::MIN, 0), -503316480);
    }

    #[test]
    fn normalization_keeps_the_truncated_reciprocal() {
        assert_eq!(root_q16(u32::MAX), 0xffffff);
        assert_eq!(planar([255, -255]), (0, [255, -255]));
        assert_eq!(planar([1536, 2048]), (2560, [39321, 52428]));
    }

    #[test]
    fn round_products_separately() {
        let axes = [[32768, 0, 0], [32768, 0, 0], [0, 0, 65536]];
        assert_eq!(rotate(&axes, [1, -1, 7]), [-1, 0, 7]);
        assert_eq!(product(i32::MIN, -65536), i32::MIN);
    }

    #[test]
    fn rotate_then_negate_translation() {
        let pose = Pose {
            basis: [[0, 65536, 0], [-65536, 0, 0], [0, 0, 32768]],
            origin: [4, -7, 3],
        };
        assert_eq!(pose.point([5, 2, 1]), [2, -2, 3]);
        assert_eq!(pose.inverse().origin, [7, 4, -1]);
    }
}
