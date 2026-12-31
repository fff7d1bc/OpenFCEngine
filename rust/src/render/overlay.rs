//! Collect only geometry and lights admitted by this camera. The stock
//! terrain starts a new capture. All wider windows append to one separate
//! list, in the order in which the wide camera will merge them.
use super::{
    packet::BYTES,
    terrain::{HEIGHTS, SAMPLE_BYTES, SIDE, TILES},
    wide,
};
use crate::{geometry::Vec3, records::Records, terrain::CELL};

mod fire;
mod lights;
mod shadows;
pub(super) use fire::Billboard;
use fire::Fire;
pub use fire::FirePass;
pub use lights::LightPass;
use shadows::Casters;
pub use shadows::Shadows;
pub use shadows::{LIMIT, Vertex};

const FACES: usize = 4096;
const PACKETS: usize = wide::MAX_PACKETS as usize;
const SAMPLES: u32 = SIDE * SIDE * HEIGHTS;
const WALL: u8 = 1;
const LEDGE: u8 = 2;

#[derive(Clone, Copy, Default, PartialEq)]
#[repr(C)]
pub(in crate::render) struct Corner {
    pub(in crate::render) x: i32,
    pub(in crate::render) y: i32,
    pub(in crate::render) z: i32,
    pub(in crate::render) depth: i32,
}
impl Corner {
    const EMPTY: Self = Self {
        x: 0,
        y: 0,
        z: 0,
        depth: 0,
    };
}

#[derive(Clone, Copy)]
#[repr(C)]
pub struct Face {
    pub(in crate::render) count: u32,
    pub(in crate::render) points: [Corner; 4],
}
impl Face {
    const EMPTY: Self = Self {
        count: 0,
        points: [Corner::EMPTY; 4],
    };

    // Lift decks need only axis-aligned wall quads. A purchase sign
    // can also sit under a walkway or against a diagonal wall.
    fn occlusion(&self, signs: bool) -> Tag {
        if self.count != 4 && !(signs && self.count == 3) {
            return Tag::EMPTY;
        }
        let points = &self.points[..self.count as usize];
        let first = points[0];
        let fixed_x = points.iter().all(|p| p.x == first.x);
        let fixed_z = points.iter().all(|p| p.z == first.z);
        if fixed_x && fixed_z {
            return Tag::EMPTY;
        }
        let role = if self.count == 4 && (fixed_x || fixed_z) {
            WALL
        } else if signs
            && (fixed_x
                || fixed_z
                || points.iter().all(|p| p.y == first.y)
                || points.iter().all(|p| p.x - first.x == p.z - first.z)
                || points.iter().all(|p| p.x - first.x == first.z - p.z))
        {
            LEDGE
        } else {
            return Tag::EMPTY;
        };
        let mut tag = Tag {
            role,
            height: first.y,
            ..Tag::EMPTY
        };
        for (out, corner) in tag.depth.iter_mut().zip(points) {
            *out = corner.depth as i16;
            tag.height = tag.height.max(corner.y);
        }
        tag
    }
}

struct Terrain {
    start: u32,
    count: usize,
    failed: bool,
    faces: [Face; FACES],
    flowing: [bool; FACES],
}
impl Terrain {
    const EMPTY: Self = Self {
        start: 0,
        count: 0,
        failed: false,
        faces: [Face::EMPTY; FACES],
        flowing: [false; FACES],
    };
}

#[derive(Default)]
struct Section {
    x: i32,
    z: i32,
    points: u32,
    heights: u32,
}
impl Section {
    fn corner(&self, r: Records<'_>, point: u32) -> Option<Corner> {
        let offset = point.wrapping_sub(self.points);
        if !offset.is_multiple_of(SAMPLE_BYTES) || offset >= SAMPLE_BYTES * SAMPLES {
            return None;
        }
        let index = offset / SAMPLE_BYTES;
        let y = i32::from(r.u8(self.heights + index) as i8);
        let depth = i32::from(r.u16(point + 4) as i16);
        Some(Corner {
            x: (self.x + (index / (SIDE * HEIGHTS)) as i32) * CELL,
            y: y * 256,
            z: (self.z + ((index / HEIGHTS) % SIDE) as i32) * CELL,
            depth,
        })
    }
}

/// One pointer-free store owns the entire visit. Only the presentation
/// adapter lends slices across the host boundary, after capture closes.
pub struct Frame {
    pub active: bool,
    expanded: bool,
    x: u32,
    z: u32,
    table: u32,
    section: Section,
    terrain: [Terrain; 2],
    pub casters: Casters,
    pub fire: Fire,
}

impl Frame {
    pub const fn new() -> Self {
        Self {
            active: false,
            expanded: false,
            x: 0,
            z: 0,
            table: 0,
            section: Section {
                x: 0,
                z: 0,
                points: 0,
                heights: 0,
            },
            terrain: [Terrain::EMPTY, Terrain::EMPTY],
            casters: Casters::new(),
            fire: Fire::new(),
        }
    }

    pub fn begin(&mut self, expanded: bool, enabled: bool, z: u32, x: u32, table: u32) {
        if !expanded {
            self.active = enabled;
            self.casters.clear();
            self.fire.clear();
            for map in &mut self.terrain {
                map.count = 0;
                map.failed = false;
            }
        }
        if self.active {
            self.expanded = expanded;
            self.z = z;
            self.x = x;
            self.table = table;
            self.section.points = 0;
            if z > 511 || x > 511 {
                self.terrain[expanded as usize].failed = true;
            }
        }
    }

    pub fn section(&mut self, samples: u32, points: u32, origin: u32) {
        if !self.active {
            return;
        }
        let offset = origin.wrapping_sub(self.table).wrapping_sub(8);
        if !offset.is_multiple_of(20) || offset >= TILES * TILES * 20 {
            self.terrain[self.expanded as usize].failed = true;
            return;
        }
        let index = offset / 20;
        self.section = Section {
            x: (self.x.wrapping_add(index / TILES) << 4) as i32,
            z: (self.z.wrapping_add(index % TILES) << 4) as i32,
            points,
            heights: samples.wrapping_add(12),
        };
    }

    pub fn face(&mut self, r: Records<'_>, packet: u32, points: [u32; 4], flowing: bool) {
        let map = &mut self.terrain[self.expanded as usize];
        if !self.active || map.failed {
            return;
        }
        if map.count == 0 {
            map.start = packet;
        }
        if self.section.points == 0
            || map.count == FACES
            || packet != map.start.wrapping_add(map.count as u32 * BYTES)
        {
            map.failed = true;
            return;
        }
        map.flowing[map.count] = flowing;
        let face = &mut map.faces[map.count];
        map.count += 1;
        face.count = if points[0] == points[3] { 3 } else { 4 };
        for (corner, key) in face.points[..face.count as usize].iter_mut().zip(points) {
            let Some(point) = self.section.corner(r, key) else {
                map.failed = true;
                return;
            };
            // Invalid depth or an empty height slot skips this polygon
            // while preserving the address of every later packet.
            if point.y == -128 * 256 || point.depth <= 0 {
                face.count = 0;
                break;
            }
            *corner = point;
        }
    }

    pub fn terrain(
        &self,
        expanded: bool,
        address: impl FnOnce(u32) -> u32,
    ) -> Option<(u32, &[Face])> {
        let map = &self.terrain[expanded as usize];
        let stock = &self.terrain[0];
        if !self.active || map.failed || map.count == 0 || stock.count == 0 {
            return None;
        }
        let base = if expanded {
            address(stock.start)
        } else {
            stock.start
        };
        (base != 0).then_some((base, &map.faces[..map.count]))
    }

    #[cfg(not(test))]
    pub fn faces(&self, expanded: bool) -> &[Face] {
        let map = &self.terrain[expanded as usize];
        &map.faces[..map.count]
    }

    pub fn close(
        &mut self,
        r: Records<'_>,
        expanded: bool,
        work: &mut Shadows,
        mut address: impl FnMut(u32) -> u32,
    ) -> bool {
        if !self.active {
            return false;
        }
        self.active = false;
        let map = &self.terrain[expanded as usize];
        let stock = &self.terrain[0];
        if map.failed || self.casters.is_empty() || map.count == 0 || stock.count == 0 {
            return false;
        }
        let base = if expanded {
            address(stock.start)
        } else {
            stock.start
        };
        if base == 0 {
            return false;
        }
        work.conform(r, map, &self.casters, base, |key| {
            if expanded { address(key) } else { key }
        });
        true
    }
}

#[derive(Clone, Copy, Default, PartialEq)]
#[repr(C)]
pub(in crate::render) struct Tag {
    pub(in crate::render) depth: [i16; 4],
    pub(in crate::render) height: i32,
    pub(in crate::render) role: u8,
}
impl Tag {
    const EMPTY: Self = Self {
        depth: [0; 4],
        height: 0,
        role: 0,
    };
}

#[repr(C)]
pub struct Occlusion {
    pub(in crate::render) base: u32,
    pub(in crate::render) tags: [Tag; PACKETS],
}
impl Occlusion {
    pub const fn new() -> Self {
        Self {
            base: 0,
            tags: [Tag::EMPTY; PACKETS],
        }
    }
    pub fn prepare(
        &mut self,
        base: u32,
        terrain: &[Face],
        models: impl Iterator<Item = (u32, [i16; 4], i32, u8)>,
    ) -> bool {
        let mut models = models.peekable();
        if models.peek().is_none() {
            return false;
        }
        self.base = base;
        self.tags.fill(Tag::EMPTY);
        let mut signs = false;
        for (packet, depth, height, role) in models {
            let offset = packet.wrapping_sub(base);
            let index = (offset / BYTES) as usize;
            if !offset.is_multiple_of(BYTES) || index < terrain.len() || index >= PACKETS {
                return false;
            }
            self.tags[index] = Tag {
                depth,
                height,
                role,
            };
            signs |= role == wide::SIGN;
        }
        for (tag, face) in self.tags.iter_mut().zip(terrain) {
            *tag = face.occlusion(signs);
        }
        true
    }
}

#[cfg(test)]
mod tests;
