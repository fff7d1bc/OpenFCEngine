//! A guided shot uses both kinds of unit vector. `guidance` rescales by
//! length to aim. Banking uses the packed reciprocal root in `normalize`,
//! as do terrain normals and collision impulses. The rounding difference can
//! change a later movement step.
use super::{Vec3, product, root_q16};
use crate::records::Records;
use core::array::from_fn;

pub fn dot(a: Vec3, b: Vec3) -> i32 {
    a.into_iter()
        .zip(b)
        .fold(0i32, |sum, (x, y)| sum.wrapping_add(product(x, y)))
}

fn cross_with(a: Vec3, b: Vec3, multiply: impl Fn(i32, i32) -> i32) -> Vec3 {
    from_fn(|axis| {
        let j = (axis + 1) % 3;
        let k = (axis + 2) % 3;
        multiply(a[j], b[k]).wrapping_sub(multiply(a[k], b[j]))
    })
}

pub fn cross(a: Vec3, b: Vec3) -> Vec3 {
    cross_with(a, b, product)
}

/// Model transforms discard two bits of each operand before multiplying.
pub fn coarse_cross(a: Vec3, b: Vec3) -> Vec3 {
    cross_with(a, b, |x, y| (x >> 2).wrapping_mul(y >> 2) >> 12)
}

pub fn smooth(previous: Vec3, request: Vec3) -> Vec3 {
    from_fn(|i| previous[i].wrapping_mul(3).wrapping_add(request[i]) >> 2)
}

/// The sign of a wrapping difference selects the larger magnitude.
/// This matters for the unrepresentable magnitude of i32::MIN.
pub fn largest(point: Vec3) -> i32 {
    let greater = |a: i32, b: i32| if b.wrapping_sub(a) < 0 { a } else { b };
    let [x, y, z] = point.map(i32::wrapping_abs);
    greater(greater(x, y), z)
}

pub fn normalize(r: Records<'_>, point: Vec3) -> Vec3 {
    // Bring the largest component to bit 20 before squaring.
    let exponent = 31 - largest(point).leading_zeros().min(31);
    let scaled = if exponent > 20 {
        point.map(|x| x >> (exponent - 20))
    } else {
        point.map(|x| x << (20 - exponent))
    };
    let square = dot(scaled, scaled);
    if square <= 0 {
        return point;
    }
    let factor = inverse_root(r, square);
    scaled.map(|x| product(x, factor))
}

const ROOTS: u32 = 0x4a2b58;
pub(crate) const ENTRIES: u32 = 1024;

pub(crate) fn root_words() -> impl Iterator<Item = u16> {
    (0..ENTRIES).map(|i| {
        let reciprocal = u32::MAX.checked_div(i).unwrap_or(u32::MAX);
        let root = root_q16(reciprocal);
        let shift = 21u32.saturating_sub(root.leading_zeros());
        (((root >> shift) << 5) | shift) as u16
    })
}

/// Keep the leading eleven bits of each reciprocal root. The low five
/// bits encode the shift needed to restore its magnitude.
pub fn begin_roots(r: Records<'_>, allocate: impl FnOnce(u32) -> u32) {
    let table = allocate(2 * ENTRIES);
    r.set_u32(ROOTS, table);
    for (i, word) in root_words().enumerate() {
        r.set_u16(table + 2 * i as u32, word);
    }
}

pub fn end_roots(r: Records<'_>, free: impl FnOnce(u32)) {
    let table = r.u32(ROOTS);
    if table != 0 {
        free(table);
    }
}

/// Look up the packed reciprocal for a positive 16.16 squared length.
pub fn inverse_root(r: Records<'_>, square: i32) -> i32 {
    // Shift the square by pairs of bits so its root needs a whole-bit shift.
    let shift = 22u32.saturating_sub(square.leading_zeros() & !1);
    let index = (square as u32) >> shift;
    let packed = r.u16(r.u32(ROOTS) + 2 * index);
    (i32::from(packed >> 5) << (packed & 31)) >> (shift / 2)
}

/// Length and direction for velocities spanning several scales. The
/// division truncates the half-length before taking the reciprocal.
pub fn guidance(point: Vec3) -> (i32, Vec3) {
    let size = largest(point);
    let scaled = if size < 512 {
        point.map(|x| x << 10)
    } else if size > 0x800000 {
        point.map(|x| x >> 10)
    } else {
        point
    };
    let length = root_q16(dot(scaled, scaled) as u32);
    let direction = if length < 2 {
        point
    } else {
        let factor = (0x8000_0000u32 / (length >> 1)) as i32;
        scaled.map(|x| product(x, factor))
    };
    let speed = if size < 512 {
        length >> 10
    } else if size > 0x800000 {
        length << 10
    } else {
        length
    };
    (speed as i32, direction)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn component_extremes_and_projection_precision() {
        assert_eq!(largest([i32::MIN, 0, 0]), i32::MIN);
        assert_eq!(largest([0, i32::MIN, 0]), 0);
        let up = [0, 65536, 0];
        let motion = [-123456, 234, 345];
        assert_eq!(cross(cross(up, motion), up), [-123456, 0, 345]);
        assert_eq!(
            coarse_cross(coarse_cross(up, motion), up),
            [-123456, 0, 344]
        );
        assert_eq!(smooth([-3, 1, i32::MAX], [0, -4, 4]), [-3, -1, -536870912]);
        assert_eq!(guidance([0; 3]), (0, [0; 3]));
        assert_eq!(guidance([1, 0, 0]), (1, [65536, 0, 0]));
        assert_eq!(guidance([0, 0, 0x1000000]), (0x1000000, [0, 0, 65536]));
    }

    #[test]
    fn packed_roots_keep_less_precision_than_guidance() {
        fixture(0x4a0000, 65536, |r| {
            assert_eq!(normalize(r, [0; 3]), [0; 3]);
            begin_roots(r, |_| 0x4a5000);
            let offset = [-8192, 0, 0];
            assert_eq!(guidance(offset), (8192, [-65536, 0, 0]));
            assert_eq!(normalize(r, offset), [-65504, 0, 0]);
        });
    }
}
