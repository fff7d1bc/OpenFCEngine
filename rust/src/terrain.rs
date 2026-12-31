//! A map column contains the floors and walls at one (X,Z) cell.
//! Walking and ray casts agree on the faces, but answer different
//! questions about them. A height sample can consider moving platforms.
#![forbid(unsafe_code)]
use crate::actors::Actor;
use crate::actors::fields;
use crate::contacts::Part;
use crate::geometry::{Vec3, normalize};
use crate::records::Records;
use core::array::from_fn;

pub mod flight;
pub mod level;
pub mod lighting;
mod ray;
pub mod sections;
pub use ray::{Footprint, Hit, beam, cast};

pub(crate) const GRID: u32 = 0x4a31ac;
const SECTION_COUNT: u32 = 104;
pub(crate) const SECTIONS: u32 = 0x4a3060;
pub(crate) const CORNERS: u32 = 0x48c608;
pub(crate) const CLASSES: u32 = 0x48c7c8;
pub(crate) const DIRECTORY: u32 = 972;
pub(crate) const SECTION_HEADER: u32 = 1488;
pub(crate) const CELL: i32 = 8192;
const MATERIALS: u32 = 0x370;
const MAX_FACES: usize = 15;
const LAST_TRIANGLE: u32 = 59;
pub(crate) const LAST_SURFACE: u32 = 70;
pub(crate) const SUPPORT_COUNT: u32 = 0x4a3020;
pub(crate) const SUPPORT_LIST: u32 = 0x4a39c8;

#[derive(Clone, Copy)]
struct Face {
    mesh: u32,
    channel: u32,
}

impl Face {
    fn class(self, r: Records<'_>) -> u8 {
        r.u8(CLASSES + self.mesh)
    }
}

struct Column {
    block: u32,
    corners: u32,
    start: u32,
    count: u32,
    u: i32,
    v: i32,
}

fn dimensions(r: Records<'_>) -> (u32, i32, i32) {
    let grid = r.u32(GRID);
    (
        grid,
        (r.u32(grid + 4) as i32).wrapping_sub(1),
        (r.u32(grid + 8) as i32).wrapping_sub(1),
    )
}

impl Column {
    fn at(r: Records<'_>, x: i32, z: i32) -> Option<Self> {
        if x < 0 || z < 0 {
            return None;
        }
        let (grid, width, height) = dimensions(r);
        let (row, col) = (x >> 17, z >> 17);
        if col >= width || row >= height {
            return None;
        }
        // The extra row and column supply boundary heights. Width still
        // includes that column when indexing the section directory.
        let index = (row as u32)
            .wrapping_mul(width as u32 + 1)
            .wrapping_add(col as u32);
        let entry = r.u32((grid + 36).wrapping_add(index << 2));
        let block = r.u32(r.u32(SECTIONS) + (entry & 0xfffc));
        let line = ((x >> 13) & 15) as u32;
        let cell = line * 16 + ((z >> 13) & 15) as u32;
        let faces = u32::from(r.u16(block + DIRECTORY + cell * 2));
        let count = faces & 15;
        if count == 0 {
            return None;
        }
        Some(Self {
            block,
            corners: block + 3 * (cell + line + 4),
            start: block + SECTION_HEADER + (faces >> 4),
            count,
            u: (z & (CELL - 1)) << 3,
            v: (x & (CELL - 1)) << 3,
        })
    }
    fn faces<'a>(&self, r: Records<'a>) -> impl Iterator<Item = Face> + use<'a> {
        let start = self.start;
        (0..self.count).map(move |i| {
            let value = r.u32(start + 4 * i);
            Face {
                mesh: (value >> 15) & 127,
                channel: (value >> 13) & 3,
            }
        })
    }
    fn material(&self, r: Records<'_>, face: Face) -> u32 {
        u32::from(r.u8(self.block + MATERIALS + face.channel))
    }
    fn heights<const N: usize>(&self, r: Records<'_>, face: Face) -> [i32; N] {
        from_fn(|i| {
            let offset = r.u8(CORNERS + face.mesh * 4 + i as u32);
            i32::from(r.u8(self.corners + u32::from(offset)) as i8)
        })
    }
    fn height(&self, r: Records<'_>, face: Face) -> Option<i32> {
        let [a, b, c] = self.heights(r, face);
        let u = self.u;
        let v = self.v;
        let edge = |from: i32, to: i32| (from << 7) + (((to - from) * u) >> 9);
        let (left, right) = if face.mesh <= LAST_TRIANGLE {
            match face.class(r) >> 3 {
                0 if u + v > 65536 => return None,
                1 if u + v < 65536 => return None,
                2 if u > v => return None,
                3 if u < v => return None,
                0 | 2 => (edge(a, b), edge(c, b)),
                1 => (edge(c, a), edge(c, b)),
                3 => (edge(a, b), edge(a, c)),
                _ => (u, u),
            }
        } else {
            let [_, _, _, d] = self.heights(r, face);
            (edge(a, b), edge(d, c))
        };
        Some(2 * left + ((right - left).wrapping_mul(v) >> 15))
    }
    fn normal(&self, r: Records<'_>, face: Face) -> Vec3 {
        let [y, second, third] = self.heights(r, face);
        let (mut a, mut b) = (second - y, third - y);
        let plane = if face.mesh <= LAST_TRIANGLE {
            face.class(r) >> 3
        } else if self.u > self.v {
            3
        } else {
            let [_, _, _, fourth] = self.heights(r, face);
            a = b;
            b = fourth - y;
            2
        };
        // Map each triangular cut to its two integer slopes. Preserve
        // the vertex order on the diagonal shared by a quad's halves.
        let raw = match plane {
            1 => [-(a << 5) - b, 1056, (b << 5) - (a << 5)],
            2 => [a - (b << 5), 992, (b << 5) - (a << 5)],
            3 => [(a << 5) - (b << 5), 992, b - (a << 5)],
            _ => [a - (b << 5), 1023, b - (a << 5)],
        };
        normalize(r, raw)
    }
}

/// Mission definitions number the highest and lowest layers first.
/// Subsequent entries count upwards from the bottom.
pub fn layer_rank(layer: impl Into<i32>) -> i32 {
    match layer.into() {
        0 => -1,
        1 => -2,
        n => n - 2,
    }
}

/// A script may select the bottom (-2), top (-1) or a zero-based layer.
/// A missing layer has no height, even after a successful previous call.
pub fn ranked(r: Records<'_>, point: Vec3, rank: i32) -> i32 {
    if !(-2..=2).contains(&rank) {
        return 0;
    }
    let Some(column) = Column::at(r, point[0], point[2]) else {
        return 0;
    };
    let mut heights = [0; MAX_FACES];
    let mut count = 0;
    for face in column.faces(r).take_while(|face| face.mesh <= LAST_SURFACE) {
        if let Some(height) = column.height(r, face) {
            heights[count] = height;
            count += 1;
        }
    }
    if count == 0 {
        return 0;
    }
    let points = &mut heights[..count];
    points.sort_unstable();
    let index = match rank {
        -2 => 0,
        -1 => count - 1,
        n => n as usize,
    };
    points.get(index).copied().unwrap_or(0)
}

pub struct Sample {
    pub height: i32,
    pub normal: Vec3,
    pub material: u32,
    pub support: Option<Actor>,
}

fn inside(coordinate: i32, center: i32, extent: i32) -> bool {
    coordinate.wrapping_sub(center << 4).wrapping_abs() <= extent << 4
}

fn platform_box(r: Records<'_>, actor: Actor, point: Vec3) -> Option<i32> {
    let shape = actor.shape();
    let [x, _, z] = shape.center(r);
    let dx = x.wrapping_sub(point[0]).wrapping_abs();
    let dz = z.wrapping_sub(point[2]).wrapping_abs();
    let small = if dx.wrapping_sub(dz) < 0 { dx } else { dz };
    let distance = dz.wrapping_sub(small >> 1).wrapping_add(dx);
    let limit = i32::from(r.u16(actor.key() + fields::RADIUS) as i16) << 4;
    if distance >= limit {
        return None;
    }
    let pose = shape.pose(r);
    let mut local = pose.inverse().point(point);
    let table = shape.box_table(r);
    let count = (r.u32(table) as i32).max(1);
    let stride = r.u32(table + 4);
    let start = shape.frame_box(r, table);
    // A multipart model starts with a bounding envelope. Only the
    // individual parts can carry a rider. Stop at the first qualifying one.
    for index in i32::from(count > 1)..count {
        let part = Part::load(r, start.wrapping_add(stride.wrapping_mul(index as u32)));
        if [0, 2]
            .iter()
            .any(|&axis| !inside(local[axis], part.center[axis], part.extent[axis]))
        {
            continue;
        }
        if local[1].wrapping_add(512) < (part.center[1] - part.extent[1]) << 4 {
            continue;
        }
        local[1] = (part.center[1] + part.extent[1]) << 4;
        return Some(pose.point(local)[1].wrapping_add(128) & !255);
    }
    None
}

const SUPPORT_LIMIT: u32 = 24;
fn support_slot(index: u32) -> u32 {
    SUPPORT_LIST + 8 * index
}

/// Floor queries take the first matching surface in registration order.
pub fn register_support(r: Records<'_>, actor: Actor, material: u8) {
    let count = r.u32(SUPPORT_COUNT);
    if count == SUPPORT_LIMIT {
        return;
    }
    let entry = support_slot(count);
    r.set_u32(entry, actor.key());
    r.set_u8(entry + 4, material);
    r.set_u32(SUPPORT_COUNT, count + 1);
}

/// Swap the final entry into the removed slot. The material occupies
/// one byte, but the swap copies the entire word, including its padding.
pub fn unregister_support(r: Records<'_>, actor: Actor) {
    let count = r.u32(SUPPORT_COUNT);
    for index in 0..count as i32 {
        let entry = support_slot(index as u32);
        if r.u32(entry) != actor.key() {
            continue;
        }
        let last = count - 1;
        r.set_u32(SUPPORT_COUNT, last);
        if index as u32 == last {
            r.set_u32(entry, 0);
        } else {
            let tail = support_slot(last);
            r.set_u32(entry, r.u32(tail));
            r.set_u32(entry + 4, r.u32(tail + 4));
        }
        break;
    }
}

fn platform(r: Records<'_>, point: Vec3, ground: i32, normal: bool) -> Option<Sample> {
    for i in 0..r.u32(SUPPORT_COUNT) as i32 {
        let entry = support_slot(i as u32);
        let Some(actor) = Actor::at(r.u32(entry)) else {
            continue;
        };
        if actor.flags(r) & 0x20000000 == 0 {
            continue;
        }
        let Some(height) = platform_box(r, actor, point) else {
            continue;
        };
        if height < ground {
            break;
        }
        let normal = if normal {
            actor.shape().pose(r).basis[1]
        } else {
            [0; 3]
        };
        return Some(Sample {
            height,
            normal,
            material: u32::from(r.u8(entry + 4)),
            support: Some(actor),
        });
    }
    None
}

/// Use the highest surface below the tolerance limit. If all layers
/// are above the limit, use the lowest one. A platform can override a
/// valid floor and cannot create support where the column is empty.
pub fn floor(r: Records<'_>, point: Vec3, normal: bool, support: bool) -> Option<Sample> {
    let column = Column::at(r, point[0], point[2])?;
    let limit = point[1].wrapping_add(512);
    let mut low: Option<(i32, Face)> = None;
    let mut below: Option<(i32, Face)> = None;
    for face in column.faces(r).take_while(|face| face.mesh <= LAST_SURFACE) {
        if face.channel != 0 && column.material(r, face) & 0x40 != 0 {
            continue;
        }
        let Some(y) = column.height(r, face) else {
            continue;
        };
        if low.is_none_or(|(prev, _)| y < prev) {
            low = Some((y, face));
        }
        if y < limit && below.is_none_or(|(prev, _)| y > prev) {
            below = Some((y, face));
        }
    }
    let (height, face) = below.or(low)?;
    if support && let Some(sample) = platform(r, point, height, normal) {
        return Some(sample);
    }
    let material = if limit.wrapping_sub(height) < CELL {
        column.material(r, face)
    } else {
        0
    };
    let normal = if normal {
        column.normal(r, face)
    } else {
        [0; 3]
    };
    Some(Sample {
        height,
        normal,
        material,
        support: None,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{geometry::Pose, records::fixture};
    #[test]
    fn rider_edges_are_inclusive_in_model_units() {
        for x in 31..66 {
            assert_eq!(inside(x, 3, 1), (32..=64).contains(&x));
        }
        let pose = Pose {
            basis: [[65536, 0, 0], [0, 65536, 0], [0, 0, 65536]],
            origin: [10, 20, 30],
        };
        assert_eq!(pose.point([0, 3000, 0]), [10, 3020, 30]);
    }

    #[test]
    fn stacked_surfaces_and_the_unsupported_border() {
        fixture(0x480000, 0x40000, |r| {
            let grid = 0x4b0000;
            let block = 0x4b1000;
            r.set_u32(GRID, grid);
            r.set_u32(SECTIONS, grid + 96);
            r.set_u32(grid + 4, 2);
            r.set_u32(grid + 8, 2);
            r.set_u32(grid + 96, block);
            r.set_u16(block + DIRECTORY, 2);
            for (layer, h) in [5, 2].into_iter().enumerate() {
                r.set_u8(block + 12 + layer as u32, h);
                r.set_u32(
                    block + SECTION_HEADER + 4 * layer as u32,
                    (68 + layer as u32) << 15,
                );
                for i in 0..4 {
                    r.set_u8(CORNERS + 4 * (68 + layer as u32) + i, layer as u8);
                }
            }
            r.set_u8(block + MATERIALS, 7);
            let start = [1, 768, 1];
            let finish = [1 << 17, 100, 1];
            let low = floor(r, start, false, true).unwrap();
            assert_eq!(
                (low.height, low.material, low.support, low.normal),
                (512, 7, None, [0; 3])
            );
            assert_eq!(ranked(r, start, -1), 1280);
            assert_eq!(floor(r, [1, 769, 1], false, false).unwrap().height, 1280);
            assert!(floor(r, finish, false, false).is_none());
            let hit: Option<Hit> = cast(r, start, finish, false);
            assert_eq!(hit, None);
            assert_eq!(beam(r, finish, start), None);
            assert_eq!(Footprint::default().trace(r, start, start, false), None);
        });
    }
}
