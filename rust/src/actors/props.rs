//! Mission scenery and wrecks share a pool. Each grid cell chains the
//! short-lived props in front of its permanent scenery. Visiting a cell
//! protects it from reclamation, even if the prop misses the view mask.
use super::{CLOCK, Records};
use crate::{contacts::Shape, geometry::Vec3};

mod placement;
mod update;
mod voices;
pub use placement::{Request, create};
pub use update::visit;
pub use voices::age_voices;

pub(crate) const COLUMNS: u32 = 0x4a13f4;
pub(crate) const POOL: u32 = 0x4a13f8;
pub(crate) const GRID: u32 = 0x4a13fc;
pub(crate) const ROWS: u32 = 0x4a1400;
pub(crate) const AUDIO: u32 = 0x4a1408;
const STAMP: u32 = 4;
const HZ: u32 = 300;

// The first 75 bytes are a model instance. Mission props store their
// heading and swing amplitude in the word later used for expiry.
const VOICE_SLOT: u32 = 75;
const FLAGS: u32 = 76;
const TICKS: u32 = 77;
const MASK: u32 = 78;
const DEADLINE: u32 = 80;
const HEADING: u32 = DEADLINE;
const AMPLITUDE: u32 = HEADING + 2;
const NUMBER: u32 = 84;
const TURN: u32 = 86;
const SOUND: u32 = 87;
const NEXT: u32 = 88;
const REFLECT: u8 = 0x04;
const PAUSED: u8 = 0x08;
const HIDDEN: u8 = 0x10;
const COUNTDOWN: u8 = 0x20;
const HAS_SOUND: u8 = 0x40;
const SWING: u8 = 0x80;

pub trait Services {
    fn allocate(&self, pool: u32) -> u32;
    fn release(&self, pool: u32, prop: u32);
    fn ranked(&self, r: Records<'_>, point: Vec3, rank: i32) -> i32;
    fn draw(&self, r: Records<'_>, prop: u32);
    fn start_voice(&self, sound: u8, owner: u32, point: Vec3) -> i32;
    fn move_voice(&self, voice: i8, point: Vec3);
    fn priority(&self, voice: i8) -> u8;
    fn stop_voice(&self, voice: i8);
}

#[derive(Clone, Copy)]
struct Prop(u32);

impl Prop {
    fn shape(self) -> Shape {
        Shape::at(self.0)
    }
}

fn cell(grid: u32, index: u32) -> u32 {
    grid.wrapping_add(index.wrapping_mul(8))
}

fn cells(r: Records<'_>) -> impl Iterator<Item = u32> {
    let count = r.u32(ROWS).wrapping_mul(r.u32(COLUMNS));
    (0..=count.wrapping_sub(1) as i32).rev().map(|i| i as u32)
}

/// Pool pressure drains expired heads. After the first removal behind
/// a survivor, stop the entire pass and retry allocation just once.
fn reclaim(r: Records<'_>, host: &impl Services) {
    if r.u32(GRID) == 0 {
        return;
    }
    let cutoff = r.u32(CLOCK).wrapping_sub(5 * HZ) as i32;
    let audio = r.u32(AUDIO);
    for index in cells(r) {
        let head = cell(r.u32(GRID), index);
        if r.u32(head + STAMP) as i32 > cutoff {
            continue;
        }
        let mut prop = r.u32(head);
        while prop != 0 && r.u8(prop + FLAGS) & SWING == 0 {
            let expiry = r.u32(prop + DEADLINE) as i32;
            if expiry < 0 {
                break;
            }
            if expiry > r.u32(CLOCK) as i32 {
                prop = r.u32(prop + NEXT);
                continue;
            }

            // Stopping a voice can insert a new head. Find the incoming
            // link again before unlinking, then save the successor before
            // the pool can overwrite or reuse the record.
            Prop(prop).silence(r, host, audio);
            let head = cell(r.u32(GRID), index);
            let mut link = head;
            while r.u32(link) != prop {
                link = r.u32(link) + NEXT;
            }
            let next = r.u32(prop + NEXT);
            r.set_u32(link, next);
            host.release(r.u32(POOL), prop);
            if link != head {
                return;
            }
            prop = next;
        }
    }
}

// A paused animation keeps its old delay. A signed division can also
// yield a zero byte, even though the animation is no longer paused.
fn script_interval(rate: i32) -> Option<u8> {
    (rate != 0).then(|| (HZ as i32 / rate) as u8)
}

/// A script edits the first matching number. Search cells backwards,
/// but follow the live insertion order inside each cell.
pub fn edit(r: Records<'_>, host: &impl Services, number: u32, command: u32, value: u32) {
    const LIFETIME: u32 = 25;
    const ANIMATION_RATE: u32 = 26;
    const VISIBILITY: u32 = 27;
    let grid = r.u32(GRID);
    for index in cells(r) {
        let mut link = cell(grid, index);
        while r.u32(link) != 0 {
            let prop = r.u32(link);
            if u32::from(r.u16(prop + NUMBER)) != number {
                link = prop + NEXT;
                continue;
            }
            let flags = r.u8(prop + FLAGS);
            match command {
                LIFETIME if value == 0 => {
                    r.set_u32(link, r.u32(prop + NEXT));
                    host.release(r.u32(POOL), prop);
                }
                LIFETIME => {
                    let end = if (value as i32) < 0 {
                        u32::MAX
                    } else {
                        r.u32(CLOCK).wrapping_add(value.wrapping_mul(HZ))
                    };
                    r.set_u32(prop + DEADLINE, end);
                    r.set_u8(prop + FLAGS, flags & !SWING);
                }
                ANIMATION_RATE => match script_interval(value as i32) {
                    None => r.set_u8(prop + FLAGS, flags | PAUSED),
                    Some(interval) => {
                        r.set_u8(prop + FLAGS, flags & !PAUSED);
                        r.set_u8(prop + TICKS, interval);
                    }
                },
                VISIBILITY => r.set_u8(
                    prop + FLAGS,
                    if value == 0 {
                        flags | HIDDEN
                    } else {
                        flags & !HIDDEN
                    },
                ),
                _ => {}
            }
            return;
        }
    }
}

#[cfg(test)]
mod tests;
