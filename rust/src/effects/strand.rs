//! A strand connects two points or sockets. Its rows share a clock and
//! repeat budget, but each row has its own random walk and color fade.
use super::{Storage, World};
use crate::{
    actors::Actor, geometry::Vec3, pool::Route, random, records::Records, weapons::beam::Style,
};

pub(crate) mod endpoints;
mod rows;
#[cfg(test)]
mod tests;

pub trait Events: Storage {
    fn contact(&self, actor: Actor, amount: u16);
    fn ranked(&self, point: Vec3, rank: i32) -> i32;
    fn primary(&self) -> u32 {
        random::primary()
    }
    fn secondary(&self) -> u32 {
        random::secondary()
    }
}

pub(crate) const LIST: u32 = 0x4a2ab0;
pub(crate) const HEAD: u32 = 4;
pub(crate) const TAIL: u32 = 8;
pub(crate) const COUNT: u32 = 12;
pub(crate) const FLAGS: u32 = 14;
pub(crate) const ROWS: u32 = 16;
pub(crate) const MOTION: u32 = 20;
const AMPLITUDE: u32 = 22;
const TIMER: u32 = 24;
const RGB: u32 = 26;
const RED_RATE: u32 = 30;
const DAMAGE: u32 = 36;
const REPEATS: u32 = 38;
const INTERVAL: u32 = 40;

pub(crate) const ROW_BYTES: u32 = 16;
const VELOCITIES: u32 = 4;
pub(crate) const SEGMENTS: u32 = 8;
pub(crate) const ROW_RGB: u32 = 12;

pub(crate) const RETIRE: u16 = 1;
pub(crate) const PERIODIC: u16 = 2;
pub(crate) const ATTACHED: u16 = 8;
const ARMED: u16 = 0x0800;
const MARKED: u16 = 0x1000;
const KEEP_LIT: u16 = 0x2000;
pub(crate) const HIDDEN: u16 = 0x4000;
const REGENERATE: u16 = 0x8000;

pub fn reset(r: Records<'_>) {
    r.set_u32(LIST, 0);
}

fn mark(r: Records<'_>, key: u32) {
    r.set_u16(key + FLAGS, r.u16(key + FLAGS) | MARKED);
}

pub fn drain(r: Records<'_>) {
    // The mission owns the storage. The final flags stay visible to
    // effect owners after the head of the strand list has been cleared.
    let mut key = r.u32(LIST);
    while key != 0 {
        mark(r, key);
        key = r.u32(key);
    }
    reset(r);
}

fn initialize(r: Records<'_>, key: u32, head: u32, tail: u32, style: &Style) {
    r.set_u32(key, 0);
    r.set_u32(key + HEAD, head);
    r.set_u32(key + TAIL, tail);
    r.set_u16(key + COUNT, style.rows as u16);
    let mut flags = style.flags;
    if flags & RETIRE != 0 {
        flags |= KEEP_LIT;
    }
    r.set_u16(key + FLAGS, flags);
    r.set_u16(key + MOTION, style.motion as u16);
    r.set_u16(key + AMPLITUDE, style.amplitude as u16);
    r.set_u16(key + INTERVAL, style.interval as u16);
    r.set_u16(key + DAMAGE, style.damage);
    r.set_u8(key + REPEATS, style.repeats as u8);
    for (i, color) in style.color.into_iter().enumerate() {
        r.set_u8(key + RGB + i as u32, color);
        let rate = if style.duration >= 16 {
            (u32::from(color) << 12) / style.duration as u32
        } else {
            0
        };
        r.set_u16(key + RED_RATE + 2 * i as u32, rate as u16);
    }
}

fn settings(bits: u16, palette: u8) -> (u16, u16, u16) {
    let shared = (bits & 1) | ((bits & 32) >> 2);
    let first = shared | ((bits >> 1) & 2);
    let second = shared | u16::from((palette & 128) >> 3);
    let flags = PERIODIC | ((bits & 2) << 12) | ((bits & 64) >> 1);
    (first, second, flags)
}

impl<H: Storage> World<'_, H> {
    fn release_ends(&self, head: u32, tail: u32) {
        for end in [head, tail] {
            if end != 0 {
                self.host.free(end);
            }
        }
    }

    fn release_rows(&self, rows: u32, count: u32) {
        for i in 0..count {
            let row = rows + i * ROW_BYTES;
            let velocity = self.r.u32(row + VELOCITIES);
            let points = self.r.u32(row);
            self.release_ends(velocity, points);
        }
        self.host.free(rows);
    }

    fn allocate_rows(&self, key: u32, style: &Style) -> bool {
        let r = self.r;
        let count = style.rows as u32;
        let rows = self.host.allocate(count * ROW_BYTES, Route::High);
        r.set_u32(key + ROWS, rows);
        if rows == 0 {
            return false;
        }
        if endpoints::head_model(r, key) == 0 {
            r.set_u16(key + FLAGS, r.u16(key + FLAGS) & !ATTACHED);
        }
        for i in 0..count {
            let row = rows + ROW_BYTES * i;
            r.set_u32(row + VELOCITIES, 0);
            r.set_u32(row, 0);
        }
        let lanes = (style.segments as u32 + 1) * 3;
        for i in 0..count {
            let row = rows + ROW_BYTES * i;
            if style.motion != 0 {
                let velocity = self.host.allocate(2 * lanes, Route::High);
                r.set_u32(row + VELOCITIES, velocity);
                if velocity == 0 {
                    self.release_rows(rows, i + 1);
                    return false;
                }
            }
            let points = self.host.allocate(4 * lanes, Route::High);
            r.set_u32(row, points);
            if points == 0 {
                self.release_rows(rows, i + 1);
                return false;
            }
            r.set_u16(row + SEGMENTS, style.segments as u16);
        }
        true
    }
}

impl<H: Events> World<'_, H> {
    /// Takes ownership of both endpoints on success and failure.
    pub fn build_strand(&self, head: u32, tail: u32, style: Style) -> u32 {
        if head == 0 || tail == 0 || style.rows < 0 || style.segments < 0 {
            self.release_ends(head, tail);
            return 0;
        }
        let r = self.r;
        let key = self.host.allocate(44, Route::High);
        if key != 0 {
            initialize(r, key, head, tail, &style);
            if self.allocate_rows(key, &style) {
                r.set_u16(key + TIMER, style.interval as u16);
                for i in 0..style.rows as u32 {
                    let row = r.u32(key + ROWS) + i * ROW_BYTES;
                    self.generate(key, row);
                }
                r.set_u32(key, r.u32(LIST));
                r.set_u32(LIST, key);
                return key;
            }
            self.host.free(key);
        }
        self.release_ends(head, tail);
        0
    }

    pub fn update_strands(&self, elapsed: u32) {
        let r = self.r;
        let mut slot = LIST;
        let mut key = r.u32(slot);
        while key != 0 {
            let flags = r.u16(key + FLAGS);
            let next = r.u32(key);
            // A mark set during the update is acted on next visit.
            if flags & MARKED != 0 {
                r.set_u32(slot, next);
                r.set_u32(key, 0);
                self.release_ends(r.u32(key + HEAD), r.u32(key + TAIL));
                self.release_rows(r.u32(key + ROWS), r.u16(key + COUNT).into());
                self.host.free(key);
            } else {
                if flags & ARMED != 0 {
                    self.advance_strand(key, elapsed);
                } else {
                    r.set_u16(key + FLAGS, flags | ARMED);
                }
                slot = key;
            }
            key = next;
        }
    }

    fn start_strand(&self, owner: u32) -> bool {
        let r = self.r;
        let link = r.u32(owner + super::ATTACHMENT);
        let source = if link == 0 { 0 } else { r.u32(link + 52) };
        let def = r.u32(owner + super::DEFINITION);
        let width = r.u16(owner + super::WIDTH);
        let bits = r.u16(def + 74);
        let (a, b, mut flags) = settings(bits, r.u8(def + 50));
        let radius = r.u16(def + 72);
        let first_radius = if bits & 8 != 0 { 0 } else { radius };
        // Fixed and attached paths allocate in opposite orders. In both
        // cases the second endpoint becomes the head of the strand.
        let (first, second) = if source != 0 {
            let actor = if r.u8(link + 56) != 0 {
                0
            } else {
                r.u32(link + 4)
            };
            if r.u8(owner + super::POLICY_HIGH) & 1 != 0 {
                flags |= ATTACHED;
            }
            let selector = r.u8(owner + super::SELECTOR);
            let first = self.actor_endpoint(actor, source, selector, width, first_radius, a);
            let second = self.actor_endpoint(actor, source, selector, 0, radius, b);
            (first, second)
        } else {
            let read = |i: usize| r.u32(owner + 88 + 4 * i as u32) as i32;
            let second = self.fixed_endpoint(read, 0, radius, b);
            let first = self.fixed_endpoint(read, width, first_radius, a);
            (first, second)
        };
        if first == 0 || second == 0 {
            self.release_ends(first, second);
            r.set_u32(owner + 100, 0);
            return false;
        }
        let old = r.u32(owner + 100);
        if old != 0 {
            mark(r, old);
        }
        let mut style = Style::custom(r, def);
        style.damage = r.u16(def + 46);
        style.flags = flags;
        let key = self.build_strand(second, first, style);
        r.set_u32(owner + 100, key);
        key != 0
    }

    pub fn strand_method(&self, owner: u32, method: u32) -> Option<u32> {
        let r = self.r;
        let stops = || (r.u8(r.u32(owner + super::DEFINITION) + 74) >> 4) & 1;
        match method {
            0 => return Some(self.start_strand(owner).into()),
            1 | 3 | 4 | 9 => {}
            2 => {
                let copy = self.host.allocate(104, Route::High);
                if copy != 0 {
                    r.copy(owner, copy, 104);
                }
                return Some(copy);
            }
            6 => return Some(stops().into()),
            7 => {
                if stops() != 0 {
                    r.set_u8(
                        owner + super::FLAGS,
                        r.u8(owner + super::FLAGS) | super::REMOVE,
                    );
                }
                return Some(1);
            }
            10 => {
                let key = r.u32(owner + 100);
                if key != 0 {
                    mark(r, key);
                }
                self.host.free(owner);
            }
            _ => return None,
        }
        Some(0)
    }
}
