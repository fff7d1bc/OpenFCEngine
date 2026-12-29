//! Each emitter owns an intrusive free list and an active list. Small
//! bursts can reuse cached scatter, but the live copies always get fresh
//! jitter, tint, size and placement.
use super::{
    Emitter, FLAGS, METHOD, POLICY, POSE, Route, Vec3, WIDTH, World, anchor, component, half, pose,
    tint, transform, visit, world_axes,
};
use crate::{
    effects::{
        ATTACHMENT, DEFINITION, DURATION, FINAL_TIMER, REMOVE, REPEATS, SELECTOR, duration, links,
    },
    records::Records,
};

const TOTAL: u32 = 0x511c00;
use crate::mission::flow::frame::SERIAL as FRAME;
pub(crate) const LIMIT: i32 = 700;
const TIME: u16 = 0x1fff;
const FREE: u32 = 100;
pub(crate) const ACTIVE: u32 = 104;
const STORAGE: u32 = 108;
const ACCELERATION: u32 = 114;
const TARGET: u32 = 118;
const DRAG: u32 = 124;
const MASS: u32 = 126;
const MIN_SPEED: u32 = 128;
const MAX_SPEED: u32 = 130;
const MIN_PITCH: u32 = 132;
const MAX_PITCH: u32 = 134;
const BURST: u32 = 136;
const CAPACITY: u32 = 138;
pub(crate) const DRAW: u32 = 141;
const SIZE: u32 = 142;
const SPREAD: u32 = 160;
const COUNT: u32 = 164;
const CACHE: u32 = 168;

pub(crate) const BYTES: u32 = 28;
pub(crate) const POINT: u32 = 4;
const VELOCITY: u32 = 12;
const WEIGHT: u32 = 18;
pub(crate) const AGE_SIZE: u32 = 24;

fn style(r: Records<'_>, owner: u32, def: u32) {
    for (dst, src) in [
        (CAPACITY, 54),
        (BURST, 52),
        (DRAG, 68),
        (MASS, 70),
        (156, 72),
        (158, 74),
        (MIN_SPEED, 56),
        (MAX_SPEED, 58),
        (MIN_PITCH, 76),
        (MAX_PITCH, 78),
        (SPREAD, 92),
    ] {
        r.set_u16(owner + dst, r.u16(def + src));
    }
    r.copy(def + 81, owner + 143, 6);
    r.set_u8(owner + 162, r.u8(def + 94) & 15);
    r.set_u8(owner + 163, r.u8(def + 95) & 15);
    r.set_u16(owner + 166, (r.u16(def + 88) as i16).unsigned_abs());
    let size = (r.u8(def + 80) as i8).clamp(-7, 7);
    r.set_u8(owner + SIZE, if size == 0 { 1 } else { size as u8 });
    r.set_u8(owner + 140, r.u8(def + 90));
    r.set_u8(owner + DRAW, r.u8(def + 91));
    let forward = world_axes(r, half(r, def + 62), -half(r, def + 64), 0)[2];
    let speed = half(r, def + 66);
    for (i, axis) in forward.into_iter().enumerate() {
        r.set_u16(owner + TARGET + 2 * i as u32, component(axis, speed));
    }
}

struct Current<'a>(Records<'a>, u32);

impl pose::Placement for Current<'_> {
    fn option(&self, _: usize) -> Option<u8> {
        None
    }
    fn word(&self, i: usize) -> i32 {
        self.0.u32(self.1 + POSE + 4 * i as u32) as i32
    }
    fn put(&mut self, i: usize, value: i32) {
        self.0.set_u32(self.1 + POSE + 4 * i as u32, value as u32);
    }
    fn width(&self) -> u16 {
        self.0.u16(self.1 + WIDTH)
    }
    fn set_width(&mut self, value: u16) {
        self.0.set_u16(self.1 + WIDTH, value);
    }
    fn selector(&self) -> u8 {
        self.0.u8(self.1 + SELECTOR)
    }
    fn set_selector(&mut self, value: u8) {
        self.0.set_u8(self.1 + SELECTOR, value);
    }
}

impl<H: Emitter> World<'_, H> {
    fn limits(&self, def: u32) -> bool {
        let r = self.r;
        let mut burst = half(r, def + 52);
        let mut capacity = half(r, def + 54);
        if capacity == -1 {
            capacity = burst;
        }
        capacity = capacity.min(LIMIT);
        r.set_u16(def + 54, capacity as u16);
        if capacity <= 0 {
            return false;
        }
        burst = burst.min(capacity);
        // Keep the writes to the definition for all later instances.
        if self.host.crowded() && burst > 10 {
            r.set_u16(def + 54, (capacity / 2) as u16);
            burst /= 2;
        }
        r.set_u16(def + 52, burst as u16);
        true
    }

    fn cells(&self, owner: u32, def: u32) -> bool {
        let r = self.r;
        let count = u32::from(r.u16(owner + CAPACITY));
        let base = self.host.allocate(count * BYTES, Route::High);
        r.set_u32(owner + STORAGE, base);
        r.set_u32(owner + ACTIVE, 0);
        if base == 0 {
            return false;
        }
        for i in 0..count {
            let cell = base + i * BYTES;
            r.set_u32(cell, if i + 1 < count { cell + BYTES } else { 0 });
        }
        r.set_u32(owner + FREE, base);
        r.set_u16(owner + COUNT, 0);
        r.set_u16(owner + 112, 0);
        r.set_u16(owner + 116, 0);
        let acceleration = -(half(r, def + 60) << 12) / 100;
        r.set_u16(owner + ACCELERATION, acceleration as u16);
        tint::begin(r, owner);
        let burst = half(r, owner + BURST);
        let cache = if burst < count as i32 {
            self.host
                .allocate((burst as u32).wrapping_mul(BYTES), Route::High)
        } else {
            0
        };
        r.set_u32(owner + CACHE, cache);
        true
    }

    pub fn create_cloud(&self, def: u32) -> u32 {
        let r = self.r;
        let owner = self.host.allocate(172, Route::High);
        if owner == 0 {
            return 0;
        }
        pose::initialize(r, owner, def);
        if self.limits(def) {
            style(r, owner, def);
            if self.cells(owner, def) {
                r.set_u32(owner + METHOD, 2);
                r.set_u16(owner + 8, r.u16(owner + CAPACITY));
                r.set_u16(owner + 10, 0);
                return owner;
            }
        }
        self.host.free(owner);
        0
    }

    fn release_cloud(&self, owner: u32) {
        let r = self.r;
        r.set_u32(
            TOTAL,
            r.u32(TOTAL).wrapping_sub(half(r, owner + COUNT) as u32),
        );
        let cache = r.u32(owner + CACHE);
        if cache != 0 {
            self.host.free(cache);
        }
        self.host.free(r.u32(owner + STORAGE));
        self.host.free(owner);
    }

    fn magnitude(&self, value: i32) -> i32 {
        if value < 0 {
            (((self.host.secondary() & 4095) * value.unsigned_abs()) >> 12) as i32
        } else {
            value
        }
    }

    fn scatter(&self, owner: u32, cell: u32) {
        let r = self.r;
        let yaw = ((self.host.secondary() & 65535) >> 4) as i32;
        let base = half(r, owner + MIN_PITCH);
        let range = half(r, owner + MAX_PITCH) - base;
        let pitch =
            base + ((self.host.secondary() & 65535).wrapping_mul(range as u32) >> 16) as i32;
        let mut speed = half(r, owner + MAX_SPEED);
        let low = half(r, owner + MIN_SPEED);
        let span = (speed - low) as i16;
        if span != 0 {
            let offset = (self.host.secondary() & 4095).wrapping_mul(span as u32) >> 12;
            speed = i32::from((low + offset as i32) as i16);
        }
        let axis = world_axes(r, yaw, pitch, 0)[1];
        let spread = self.magnitude(half(r, owner + SPREAD));
        for (i, axis) in axis.into_iter().enumerate() {
            r.set_u16(cell + POINT + 2 * i as u32, component(axis, spread));
            r.set_u16(cell + VELOCITY + 2 * i as u32, component(axis, speed));
        }
        let mass = self.magnitude(half(r, owner + MASS));
        r.set_u16(cell + 10, mass as u16);
        let reciprocal = 0x1000000 / mass.max(1);
        let weight = (half(r, owner + DRAG) * i32::from(reciprocal as i16)) >> 12;
        r.set_u16(cell + WEIGHT, weight as u16);
    }

    fn jitter(&self, field: u32, bits: u8) {
        if bits == 0 {
            return;
        }
        let r = self.r;
        for i in 0..3 {
            let step = (self.host.secondary() as i32) >> (32 - bits);
            let dst = field + 2 * i;
            r.set_u16(dst, r.u16(dst).wrapping_add(step as u16));
        }
    }

    fn publish_cell(&self, owner: u32, cell: u32, basis: u32, age: u16) {
        let r = self.r;
        tint::start(r, owner, cell);
        self.jitter(cell + VELOCITY, r.u8(owner + 162));
        self.jitter(cell + POINT, r.u8(owner + 163));
        let local = r.u8(owner + POLICY + 1) & 1 != 0;
        let pose = if local { owner + POSE } else { basis };
        transform(r, pose, cell + VELOCITY);
        transform(r, pose, cell + POINT);
        for i in 0..3 {
            let mut offset = r.u32(pose + 36 + 4 * i);
            if !local {
                offset = offset.wrapping_sub(r.u32(owner + 40 + 4 * i));
            }
            let dst = cell + POINT + 2 * i;
            r.set_u16(dst, r.u16(dst).wrapping_add((offset >> 4) as u16));
        }
        r.set_u8(cell + 20, 0);
        let size = r.u8(owner + SIZE) as i8;
        let size = if size < 0 {
            1 + self.host.secondary() % u32::from(size.unsigned_abs())
        } else {
            size as u32
        };
        r.set_u16(cell + AGE_SIZE, age | ((size as u16) << 13));
        r.set_u32(cell, r.u32(owner + ACTIVE));
        r.set_u16(owner + COUNT, r.u16(owner + COUNT).wrapping_add(1));
        r.set_u32(owner + ACTIVE, cell);
    }

    fn emit_cloud(&self, owner: u32, first: bool) {
        let r = self.r;
        let cache = r.u32(owner + CACHE);
        let basis = anchor(r, owner, true);
        let age = duration(r.u32(r.u32(owner + DEFINITION) + 32)) as u16 & TIME;
        if r.u16(owner + MIN_SPEED) == u16::MAX {
            r.set_u16(owner + MIN_SPEED, r.u16(owner + MAX_SPEED));
        }
        for i in 0..half(r, owner + BURST) {
            let source = cache + i as u32 * BYTES;
            if cache != 0 && first {
                self.scatter(owner, source);
            }
            let cell = r.u32(owner + FREE);
            if cell == 0 {
                return;
            }
            r.set_u32(owner + FREE, r.u32(cell));
            if cache == 0 {
                self.scatter(owner, cell);
            } else {
                r.copy(source, cell, BYTES as usize);
            }
            // A rejected particle still consumes a free cell and scatter.
            let count = r.u32(TOTAL);
            if count as i32 >= LIMIT {
                return;
            }
            r.set_u32(TOTAL, count.wrapping_add(1));
            self.publish_cell(owner, cell, basis, age);
        }
    }

    pub fn cloud_method(&self, owner: u32, method: u32) -> Option<u32> {
        let r = self.r;
        let link = r.u32(owner + ATTACHMENT);
        Some(match method {
            0 => {
                if link != 0 {
                    let source = match links::model(r, link) {
                        0 => link,
                        model => model,
                    };
                    for i in [40, 44, 48] {
                        r.set_u32(owner + i, r.u32(source + i));
                    }
                }
                self.emit_cloud(owner, true);
                r.set_u16(owner + FINAL_TIMER, 0);
                r.set_u16(owner + DURATION, 0);
                1
            }
            1 => {
                pose::refresh(
                    r,
                    r.u32(owner + DEFINITION),
                    0,
                    link,
                    &mut Current(r, owner),
                );
                self.emit_cloud(owner, false);
                1
            }
            7 => 0,
            10 => {
                self.release_cloud(owner);
                0
            }
            _ => return None,
        })
    }

    fn below_floor(&self, cell: u32, basis: u32) -> bool {
        let r = self.r;
        if half(r, cell + VELOCITY + 2) >= 0 {
            return false;
        }
        let point: Vec3 = core::array::from_fn(|i| {
            let axis = i as u32;
            (r.u32(basis + 36 + 4 * axis) as i32)
                .wrapping_add(half(r, cell + POINT + 2 * axis) << 4)
        });
        point[1] < self.host.floor(point)
    }

    fn tick_cloud(&self, owner: u32, elapsed: u32) {
        let r = self.r;
        let basis = anchor(r, owner, false);
        let mut link = owner + ACTIVE;
        let mut cell = r.u32(link);
        if cell == 0 && r.u8(owner + REPEATS) == u8::MAX {
            r.set_u8(owner + FLAGS, r.u8(owner + FLAGS) | REMOVE);
            return;
        }
        let radial = r.u8(owner + DRAW) & 1 != 0;
        let step = ((elapsed << 12) as i32) / 300;
        let frame = r.u32(FRAME);
        let tint = tint::steps(r, owner, elapsed);
        let mut index = 0;
        while cell != 0 {
            let next = r.u32(cell);
            let phase = frame ^ index;
            advance(r, owner, cell, step, radial);
            if phase & 3 == 0 {
                tint::apply(r, owner, cell, tint);
            }
            let hit =
                phase & 7 == 0 && r.u8(owner + POLICY) & 2 == 0 && self.below_floor(cell, basis);
            let age = if hit {
                None
            } else {
                remaining(r.u16(cell + AGE_SIZE), elapsed)
            };
            if let Some(age) = age {
                r.set_u16(cell + AGE_SIZE, age);
                link = cell;
            } else {
                // Keep the predecessor when two consecutive cells retire.
                r.set_u32(link, next);
                r.set_u32(cell, r.u32(owner + FREE));
                r.set_u16(owner + COUNT, r.u16(owner + COUNT).wrapping_sub(1));
                r.set_u32(owner + FREE, cell);
                r.set_u32(TOTAL, r.u32(TOTAL).wrapping_sub(1));
            }
            cell = next;
            index += 1;
        }
    }

    pub fn update_clouds(&self, head: u32, ticks: u32) {
        visit(self.r, head, |owner| self.tick_cloud(owner, ticks));
    }
}

// Expiry is signed 16-bit. Preserve the high bits of the full
// subtraction when the timer survives, even if they alter the size.
fn remaining(packed: u16, ticks: u32) -> Option<u16> {
    let time = packed & TIME;
    if time == 0 {
        return Some(packed);
    }
    let next = time.wrapping_sub(ticks as u16);
    ((next as i16) > 0).then_some((packed & !TIME) | next)
}

fn advance(r: Records<'_>, owner: u32, cell: u32, step: i32, radial: bool) {
    let strength = half(r, owner + ACCELERATION);
    let weight = half(r, cell + WEIGHT);
    for i in 0..3 {
        let position = cell + POINT + 2 * i;
        let velocity = cell + VELOCITY + 2 * i;
        let gravity = if radial {
            i32::from(((half(r, position) * strength) >> 12) as i16)
        } else if i == 1 {
            strength
        } else {
            0
        };
        let speed = half(r, velocity);
        let pull = ((half(r, owner + TARGET + 2 * i) - speed) * weight) >> 12;
        let change = i32::from(pull as i16) + gravity;
        let next = (speed + (change.wrapping_mul(step) >> 12)) as i16;
        r.set_u16(velocity, next as u16);
        let delta = i32::from(next).wrapping_mul(step) >> 12;
        r.set_u16(position, r.u16(position).wrapping_add(delta as u16));
    }
}

#[cfg(test)]
#[test]
fn age_checks_the_signed_low_word_but_keeps_all_surviving_size_bits() {
    for packed in 0..=u16::MAX {
        let time = u32::from(packed) & 8191;
        for ticks in [
            0,
            1,
            time.wrapping_sub(1),
            time,
            time + 1,
            8191,
            8192,
            0x8000,
            0xe000,
            0xffff,
            0x10000,
            0x80000000,
            u32::MAX,
        ] {
            let difference = time.wrapping_sub(ticks);
            let expected = if time == 0 {
                Some(packed)
            } else if (difference as i16) <= 0 {
                None
            } else {
                Some((packed & 0xe000) | difference as u16)
            };
            assert_eq!(remaining(packed, ticks), expected);
        }
    }
}
