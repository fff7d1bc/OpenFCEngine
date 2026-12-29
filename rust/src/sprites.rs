//! One grid holds both decals loaded from a mission and timed sprites
//! from moving effects. A negative key indexes an animation by complement.
#![forbid(unsafe_code)]
use crate::{actors::CLOCK, contacts::vector, geometry::Vec3, random, records::Records, terrain};
pub mod draw;
mod grid;
mod image;
pub mod owner;
pub mod palette;
mod placement;
pub mod trail;
#[cfg(any(test, feature = "module-tests"))]
pub use grid::collect;
pub use grid::remove;
pub use placement::place;

pub(crate) const POOL: u32 = 0x4a28e0;
pub(crate) const STRIDE: u32 = 0x4a28e4;
pub(crate) const GRID: u32 = 0x4a28e8;
pub(crate) const ROWS: u32 = 0x4a28f8;
use crate::catalogue::sequences::BITMAPS;
pub(crate) const DEFINITIONS: u32 = 0x4a2bfc;
pub(crate) const COUNT: u32 = 0x4a2c00;

pub(crate) const LAST_GC: u32 = 0x4a28fc;
const CELL: u32 = 2;
const EXPIRY: u32 = 4;
const FLAGS: u32 = 8;
const RED: u32 = 9;
const START: u32 = 12;
const INTERVAL: u32 = 16;

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Template {
    pub position: Vec3,
    pub elevation: i16,
    pub width: i16,
    pub height: i16,
    pub yaw: i16,
    pub pitch: i16,
    pub roll: i16,
    pub interval: i16,
    pub kind: i8,
    pub floor: i8,
    pub flags: u8,
    pub color: [u8; 3],
}

#[repr(C)]
#[derive(Default)]
pub struct Spawn {
    pub node: u32,
    pub duration: i32,
}

fn angle(value: i16) -> i32 {
    if value < 0 {
        (random::primary() & 4095) as i32
    } else {
        value.into()
    }
}

fn bitmap(r: Records<'_>, kind: i8) -> Option<i32> {
    if kind < 0 {
        return Some(kind.into());
    }
    let bank = r.u32(BITMAPS);
    if bank == 0 {
        return None;
    }
    let count = r.u32(bank) as i32;
    (0..count).find(|&index| r.u8(bank + 4 + 8 * index as u32 + 7) == kind as u8)
}

fn floor(selector: i8) -> Option<i32> {
    match selector {
        -3 => None,
        0 => Some(-1),
        1 => Some(-2),
        s => Some(i32::from(s) - 2),
    }
}

fn color(r: Records<'_>, node: u32, rgb: [u8; 3]) {
    for (i, c) in rgb.into_iter().enumerate() {
        r.set_u8(node + RED + i as u32, c);
    }
}

impl Template {
    fn create(self, r: Records<'_>, lifetime: i32) -> u32 {
        if (self.width < 64 && self.height < 64) || r.u32(GRID) == 0 {
            return 0;
        }
        let Some(key) = bitmap(r, self.kind) else {
            return 0;
        };
        let node = grid::allocate(r);
        if node == 0 {
            return 0;
        }
        r.set_u16(node, key as u16);
        if key < 0 {
            r.set_u32(node + START, r.u32(CLOCK));
            r.set_u16(node + INTERVAL, self.interval as u16);
        }
        color(r, node, self.color);
        r.set_u8(node + FLAGS, self.flags);
        let deadline = if lifetime < 0 {
            lifetime as u32
        } else {
            r.u32(CLOCK).wrapping_add(lifetime as u32)
        };
        r.set_u32(node + EXPIRY, deadline);
        let ground = floor(self.floor).map_or(0, |layer| terrain::ranked(r, self.position, layer));
        r.set_u16(node + CELL, u16::MAX);
        // Billboards only draw yaw, but negative pitch and roll still use draws.
        let angles = [self.yaw, self.pitch, self.roll].map(angle);
        let [x, _, z] = self.position;
        let y = ground.wrapping_add(i32::from(self.elevation) << 4);
        let size = [self.width, self.height].map(|s| i32::from(s) << 4);
        place(r, node, [x, y, z], size, angles);
        node
    }

    pub fn spawn(mut self, r: Records<'_>, id: i32) -> Spawn {
        let definitions = r.u32(DEFINITIONS);
        for index in 0..r.u32(COUNT) as i32 {
            let row = r.u32(definitions + 4 * index as u32);
            if i32::from(r.u16(row) as i16) == id {
                self.kind = !index as i8;
                // The owner needs the duration even when allocation failed.
                let duration = i32::from(r.u8(row + 2)) * i32::from(self.interval);
                return Spawn {
                    node: self.create(r, duration),
                    duration,
                };
            }
        }
        Spawn::default()
    }
}

pub fn insert_permanent(r: Records<'_>, definition: u32) {
    let half = |off| r.u16(definition + off) as i16;
    let kind = r.u8(definition + 21) as i8;
    Template {
        position: vector(r, definition + 8),
        kind,
        floor: r.u8(definition + 34) as i8,
        flags: r.u8(definition + 20),
        elevation: half(22),
        width: half(24),
        height: half(26),
        yaw: half(28),
        pitch: half(30),
        roll: half(32),
        color: core::array::from_fn(|i| r.u8(definition + 35 + i as u32)),
        interval: if kind < 0 { half(40) } else { 0 },
    }
    .create(r, -1);
}

#[cfg(test)]
mod tests;
