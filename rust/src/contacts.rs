//! Detailed contact after the actor bounds test. The first model owns
//! the high half of the result, the second owns the low half.
#![forbid(unsafe_code)]
use crate::geometry::{Basis, Pose, Vec3, product};
use crate::records::Records;
use core::{array::from_fn, ops::Range};

pub const IDENTITY: u32 = 0x48c158;
pub const BASIS: u32 = 4;
pub const ORIGIN: u32 = 40;
pub const CENTER: u32 = 52;
pub const VOLUME_RADIUS: u32 = 64;
pub const HEIGHT: u32 = 68;
pub const RADIUS: u32 = 70;
const FRAME: u32 = 72;
pub const DRAW_FLAGS: u32 = 74;
pub const RADIAL: u32 = 1;

pub fn vector(r: Records<'_>, key: u32) -> Vec3 {
    from_fn(|i| r.u32(key + 4 * i as u32) as i32)
}

pub fn store_vector(r: Records<'_>, key: u32, point: Vec3) {
    for (i, value) in point.into_iter().enumerate() {
        r.set_u32(key + 4 * i as u32, value as u32);
    }
}

pub fn basis(r: Records<'_>, key: u32) -> Basis {
    from_fn(|i| vector(r, key + 12 * i as u32))
}

pub fn store_basis(r: Records<'_>, key: u32, basis: Basis) {
    for (i, column) in basis.into_iter().enumerate() {
        store_vector(r, key + 12 * i as u32, column);
    }
}

pub fn packed(r: Records<'_>, key: u32) -> Vec3 {
    from_fn(|i| i32::from(r.u16(key + 2 * i as u32) as i16))
}

/// The same shape layout is embedded in an actor model or held privately
/// by a player. Its origin and collision center can be different points.
#[derive(Clone, Copy)]
pub struct Shape(u32);

impl Shape {
    pub fn at(key: u32) -> Self {
        Self(key)
    }

    pub fn key(self) -> u32 {
        self.0
    }

    pub fn center(self, r: Records<'_>) -> Vec3 {
        vector(r, self.0 + CENTER)
    }

    /// Restore the authored identity in record order. This matters when
    /// the transform overlaps the stored basis.
    pub fn reset_basis(self, r: Records<'_>) {
        for i in 0..9 {
            r.set_u32(self.0 + BASIS + 4 * i, r.u32(IDENTITY + 4 * i));
        }
    }

    pub fn clear_model(self, r: Records<'_>) {
        r.set_u32(self.0, 0);
        r.set_u32(self.0 + VOLUME_RADIUS, 0);
        r.set_u16(self.0 + HEIGHT, 0);
        r.set_u16(self.0 + RADIUS, 0);
        r.set_u8(self.0 + DRAW_FLAGS, 0);
    }

    fn install_box(self, r: Records<'_>, model: u32, frame: u32) {
        let volume = || r.u32(model + 52).wrapping_add(8).wrapping_add(frame << 4);
        let radius = i32::from(r.u16(volume() + 12) as i16) << 4;
        r.set_u32(self.0 + VOLUME_RADIUS, radius as u32);
        r.set_u16(self.0 + HEIGHT, r.u16(volume() + 8));
        r.set_u16(self.0 + RADIUS, r.u16(volume() + 14));
    }

    pub fn set_frame(self, r: Records<'_>, frame: u32) {
        if self.frame(r) as u32 != frame {
            let model = r.u32(self.0);
            r.set_u16(self.0 + FRAME, frame as u16);
            self.install_box(r, model, frame);
        }
    }

    /// Binding restores frame zero and its box. Only initialization
    /// resets the orientation of the model.
    pub fn bind(self, r: Records<'_>, model: u32, flags: u32) {
        const FEATURES: u32 = 12;
        if model == 0 {
            self.clear_model(r);
        } else {
            r.set_u32(self.0, model);
            self.install_box(r, model, 0);
        }
        r.set_u16(self.0 + FRAME, 0);
        let mode = ((flags >> 15) & 16) | ((flags >> 12) & 8) | ((flags >> 14) & 4);
        r.set_u8(self.0 + DRAW_FLAGS, mode as u8);
        if model != 0 && r.u32(model + FEATURES) & 0x4000_0000 != 0 {
            r.set_u8(self.0 + DRAW_FLAGS, r.u8(self.0 + DRAW_FLAGS) | 64);
        }
    }

    pub fn initialize(self, r: Records<'_>, model: u32, flags: u32) {
        self.bind(r, model, flags);
        self.reset_basis(r);
    }

    pub fn volume_radius(self, r: Records<'_>) -> i32 {
        r.u32(self.0 + VOLUME_RADIUS) as i32
    }

    pub fn pose(self, r: Records<'_>) -> Pose {
        Pose {
            basis: basis(r, self.0 + BASIS),
            origin: vector(r, self.0 + ORIGIN),
        }
    }

    pub fn set_basis(self, r: Records<'_>, basis: Basis) {
        store_basis(r, self.0 + BASIS, basis);
    }

    pub fn set_origin(self, r: Records<'_>, point: Vec3) {
        store_vector(r, self.0 + ORIGIN, point);
    }

    pub fn frame(self, r: Records<'_>) -> i32 {
        i32::from(r.u16(self.0 + FRAME) as i16)
    }

    pub fn refresh_center(self, r: Records<'_>) {
        let local = self.frame_box(r, self.box_table(r));
        let center = self.pose(r).model_point(packed(r, local));
        store_vector(r, self.0 + CENTER, center);
    }

    /// Articulated models store sockets by frame. A rigid model indexes
    /// into the frame's vertices. An absent model uses the instance origin.
    pub fn socket(self, r: Records<'_>, slot: u32) -> Vec3 {
        #[cfg(all(feature = "module-tests", not(test)))]
        crate::module_tests::mounts::observe_socket(self, slot);
        const FEATURES: u32 = 12;
        const ARTICULATED: u32 = 0x0200_0000;
        const VERTICES: u32 = 28;
        const SOCKET_INDICES: u32 = 48;
        const SOCKET_FRAMES: u32 = 56;
        let model = r.u32(self.0);
        if model == 0 {
            return vector(r, self.0 + ORIGIN);
        }
        let frame = self.frame(r);
        let location = if r.u32(model + FEATURES) & ARTICULATED != 0 {
            let table = r.u32(model + SOCKET_FRAMES);
            let index = (frame as u32).wrapping_mul(r.u32(table)).wrapping_add(slot);
            (table + 4).wrapping_add(index.wrapping_mul(8))
        } else {
            let frames = r.u32(model + VERTICES);
            let index = r.u8((model + SOCKET_INDICES).wrapping_add(slot));
            let vertices = r.u32((frames + 4).wrapping_add_signed(4 * frame));
            vertices + 4 + 8 * u32::from(index)
        };
        self.pose(r).model_point(packed(r, location))
    }

    pub fn box_table(self, r: Records<'_>) -> u32 {
        r.u32(r.u32(self.0) + 52)
    }

    pub fn frame_box(self, r: Records<'_>, table: u32) -> u32 {
        (table + 8).wrapping_add_signed(self.frame(r) * 16)
    }

    fn extent(self, r: Records<'_>, offset: u32) -> i32 {
        i32::from(r.u16(self.0 + offset) as i16) << 4
    }
}

/// Grid traversal already measured horizontal separation and vertical
/// displacement. Player movement retests them against the live shapes.
pub fn bounds_overlap(
    r: Records<'_>,
    first: Shape,
    second: Shape,
    horizontal: i32,
    vertical: i32,
) -> bool {
    let inside = |distance: i32, dimension| {
        let span = first.extent(r, dimension) + second.extent(r, dimension);
        distance.wrapping_sub(span) < 0
    };
    inside(horizontal, RADIUS) && inside(vertical.wrapping_abs(), HEIGHT)
}

pub fn contact_ring(slot: u32) -> u32 {
    const RINGS: u32 = 0x50e2e0;
    RINGS.wrapping_add(slot.wrapping_mul(4 + 8 * 8))
}

// One compact model unit spans 16 world units. The table stores all
// frames of part zero, then all frames of part one, and so on.
#[derive(Clone, Copy)]
struct Boxes {
    first: u32,
    count: u32,
    stride: u32,
}

impl Boxes {
    fn load(r: Records<'_>, shape: u32) -> Option<Self> {
        const HAS_BOXES: u32 = 0x0800_0000;
        let model = r.u32(shape);
        if model == 0 || r.u32(model + 12) & HAS_BOXES == 0 {
            return None;
        }
        let shape = Shape::at(shape);
        let table = shape.box_table(r);
        Some(Self {
            first: shape.frame_box(r, table),
            count: r.u32(table),
            stride: r.u32(table + 4),
        })
    }

    fn parts(self) -> Range<u32> {
        // On compound models box zero is only the outer envelope.
        u32::from(self.count as i32 > 1)..self.count
    }

    fn part(self, r: Records<'_>, index: u32) -> Part {
        let key = self.first.wrapping_add(index.wrapping_mul(self.stride));
        Part::load(r, key)
    }

    fn overlaps(self, r: Records<'_>, bounds: &[Range<i32>; 3]) -> u32 {
        let mut hits = 0;
        for i in self.parts() {
            let part = self.part(r, i);
            if bounds.iter().enumerate().all(|(axis, projected)| {
                projected.end > part.center[axis] - part.extent[axis]
                    && projected.start < part.center[axis] + part.extent[axis]
            }) {
                hits |= part_bit(i);
            }
        }
        hits
    }
}

pub struct Part {
    pub center: Vec3,
    pub extent: Vec3,
}

impl Part {
    pub fn load(r: Records<'_>, key: u32) -> Self {
        Self {
            center: packed(r, key),
            extent: packed(r, key + 6),
        }
    }

    fn contains(&self, point: Vec3, radius: i32) -> bool {
        (0..3).all(|axis| {
            let delta = point[axis].wrapping_sub(self.center[axis] << 4);
            delta.wrapping_abs() < (self.extent[axis] << 4).wrapping_add(radius)
        })
    }

    /// Project the three half axes separately. Reduce to compact units
    /// only after adding or subtracting the full span on each axis.
    fn project(&self, pose: &Pose) -> [Range<i32>; 3] {
        let center = pose.point(self.center.map(|c| c << 4));
        from_fn(|axis| {
            let mut span = 0i32;
            for local in 0..3 {
                let radius = product(pose.basis[local][axis], self.extent[local] << 4);
                span = span.wrapping_add(radius.wrapping_abs());
            }
            (center[axis].wrapping_sub(span) >> 4)..(center[axis].wrapping_add(span) >> 4)
        })
    }
}

// Part numbers descend from bit 31. The PC masks the shift to five bits,
// including on models with more than 16 parts in one result half.
fn part_bit(index: u32) -> u32 {
    0x8000_0000u32.rotate_right(index)
}

fn radial(r: Records<'_>, boxed: u32, parts: Boxes, other: u32) -> u32 {
    let point = Shape::at(boxed)
        .pose(r)
        .inverse()
        .point(Shape::at(other).center(r));
    let radius = Shape::at(other).volume_radius(r);
    for i in parts.parts() {
        if parts.part(r, i).contains(point, radius) {
            return if i as i32 >= 0 {
                part_bit(i) | RADIAL
            } else {
                0
            };
        }
    }
    0
}

fn mutual(r: Records<'_>, first: u32, second: u32, a: Boxes, b: Boxes) -> u32 {
    if a.count > 32 || b.count > 32 {
        return 0;
    }
    let relative = Shape::at(first)
        .pose(r)
        .relative_to(&Shape::at(second).pose(r));
    let mut forward = [0; 32];
    let mut candidates = 0;
    for i in a.parts() {
        let bounds = a.part(r, i).project(&relative);
        forward[i as usize] = b.overlaps(r, &bounds);
        candidates |= forward[i as usize];
    }
    if candidates == 0 {
        return 0;
    }

    // Invert the quantized transform once. Recomputing it from the
    // original poses moves contacts at a face. Both projections must
    // agree on the same pair of parts before either bit is published.
    let inverse = relative.inverse();
    let mut hits = 0;
    for j in b.parts() {
        if candidates & part_bit(j) == 0 {
            continue;
        }
        let reverse = a.overlaps(r, &b.part(r, j).project(&inverse));
        for i in a.parts() {
            if reverse & part_bit(i) != 0 && forward[i as usize] & part_bit(j) != 0 {
                hits |= part_bit(i) | part_bit(j).rotate_left(16);
            }
        }
    }
    hits
}

/// Both keys identify shape records. Player movement can supply a
/// private collider in place of either actor's displayed model.
pub fn model_overlap(r: Records<'_>, first: u32, second: u32) -> u32 {
    let mask = overlap(r, first, second);
    #[cfg(all(feature = "module-tests", not(test)))]
    crate::module_tests::contacts::observe(1, first, second, mask);
    mask
}

fn overlap(r: Records<'_>, first: u32, second: u32) -> u32 {
    match (Boxes::load(r, first), Boxes::load(r, second)) {
        (None, None) => (RADIAL << 16) | RADIAL,
        (Some(a), None) => radial(r, first, a, second),
        (None, Some(b)) => radial(r, second, b, first).rotate_left(16),
        (Some(a), Some(b)) => mutual(r, first, second, a, b),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn compact_bounds_exclude_faces() {
        fixture(0x10000, 256, |r| {
            let a = Shape::at(0x10000);
            let b = Shape::at(0x10080);
            r.set_u16(a.key() + 70, 5);
            r.set_u16(b.key() + 70, 3);
            r.set_u16(a.key() + 68, 2);
            r.set_u16(b.key() + 68, 1);
            assert!(bounds_overlap(r, a, b, 127, -47));
            assert!(!bounds_overlap(r, a, b, 128, -47));
            assert!(!bounds_overlap(r, a, b, 127, -48));
        });
        assert_eq!(contact_ring(0), 0x50e2e0);
        assert_eq!(contact_ring(1), 0x50e324);
    }

    #[test]
    fn open_faces_allow_only_strict_overlap() {
        let part = Part {
            center: [-2, 0, 0],
            extent: [1, 1, 1],
        };
        for x in [-50, -14] {
            assert!(part.contains([x, 0, 0], 3));
        }
        for x in [-51, -13] {
            assert!(!part.contains([x, 0, 0], 3));
        }
        // Magnitude wraps at the most negative signed delta.
        assert!(part.contains([-32, i32::MIN, 0], 0));
    }

    #[test]
    fn radial_takes_first_part_and_masks_large_shifts() {
        fixture(0x10000, 0x20000, |r| {
            let (shape, radial, model, table) = (0x1ffda, 0x20100, 0x11000, 0x12000);
            r.set_u32(shape, model);
            for axis in 0..3 {
                r.set_u32(shape + BASIS + 16 * axis, 65536);
            }
            r.set_u32(model + 12, 0x0800_0000);
            r.set_u32(model + 52, table);
            r.set_u32(table, 33);
            r.set_u32(table + 4, 16);
            // Separate unused points. A zero-size part at the center
            // of a larger cube still intersects that cube.
            for part in 1..33 {
                r.set_u16(table + 8 + part * 16, 10 * part as u16);
            }
            let cube = |part: u32| {
                r.set_u16(table + 8 + part * 16, 0);
                for axis in 0..3 {
                    r.set_u16(table + 8 + part * 16 + 6 + 2 * axis, 1);
                }
            };
            cube(0);
            assert_eq!(model_overlap(r, shape, radial), 0);
            cube(32);
            assert_eq!(model_overlap(r, shape, radial), 0x8000_0001);
            cube(16);
            assert_eq!(model_overlap(r, radial, shape), 0x8001_0000);
            // The mutual projection has a fixed limit of 32 parts.
            assert_eq!(model_overlap(r, shape, shape), 0);
            r.set_u32(table, 32);
            assert_eq!(model_overlap(r, shape, shape), 0x8000_8000);
        });
    }
}
