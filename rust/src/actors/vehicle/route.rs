//! A vehicle follows one segment and may already be turning into the next.
//! The activation center and force field use the same controller at other
//! offsets. Store keys only, so callbacks see every change as it happens.
use super::{
    ALTITUDE, Actor, BANK, CURRENT, DIRECTION, FLAGS, LENGTH, LIMIT, NEXT, PITCH, PREVIOUS,
    PROGRESS, Records, SPEED, STOP, TARGET_SPEED, TIMER, VEHICLE, YAW, half, remaining,
};
use crate::actors::fields;
#[cfg(all(feature = "module-tests", not(test)))]
use crate::module_tests::routes::hooks;
use crate::{
    actors::{handler, messages},
    catalogue::graphs::{CLOSED, Graph, POINT, TAIL},
    contacts::{packed, store_vector, vector},
    geometry::{Vec3, distance2, folded_length, heading, product, sincos, world_axes},
    targeting::search::Query,
};
mod bend;
mod drive;
mod junction;
mod speed;
#[cfg(test)]
mod tests;

// Positions and deltas use signed graph units. Progress and the actor's
// position have eight more fractional bits. Only heading vectors are Q16.
const ORIGIN: u32 = 4;
const DELTA: u32 = 10;
const NEXT_DELTA: u32 = 16;
const BLEND: u32 = 22;
const NEXT_LENGTH: u32 = 34;
const EXTENT: u32 = 36;
const YAW_CHANGE: u32 = 40;
const TURN_SCALE: u32 = 42;
const PITCH_CHANGE: u32 = 44;
const RANGE: u32 = 46;
const FACTOR: u32 = 52;
const ACCEL: u32 = 54;
const DECEL: u32 = 56;
const THRESHOLD: u32 = 58;
const SELECTOR: u32 = 66;
const OLDER: u32 = 74;
const START_YAW: u32 = 76;
const NEXT_YAW: u32 = 80;
const START_PITCH: u32 = 82;
const NEXT_PITCH: u32 = 86;
const LEAN: u32 = 88;
const TARGET: u32 = 92;
const TARGET_ID: u32 = 96;
pub(super) const HEADING: u32 = 100;
const NEXT_VECTOR: u32 = 112;

const ALLOW_RETURN: u32 = 1;
const QUARTER_SPEED: u32 = 2;
const ASCEND: u32 = 16;
const ENABLE_BANK: u32 = 32;
pub(super) const LOCK_PITCH: u32 = 256;
const REVERSE: u32 = 1024;
const SNAP: u32 = 2048;
const LOCK_YAW: u32 = 4096;
const RETIRE_AT_END: u32 = 32768;
const TURN_SPEED: u32 = 65536;
const APPROACH: u32 = 0x1000_0000;
const DEPART: u32 = 0x2000_0000;
const TURN: u32 = APPROACH | DEPART;
const PENDING: i32 = -1;
const NO_SUCCESSOR: i32 = -2;

// A tick can change position and heading independently.
const MOVED: u32 = 1;
pub(super) const FACED: u32 = 2;

pub trait Services {
    fn draw(&self) -> u32;
    fn find(&self, r: Records<'_>, actor: Actor, query: Query) -> Option<Actor>;
    fn retire(&self, r: Records<'_>, actor: Actor);
    fn pose(&self, r: Records<'_>, actor: Actor);
    fn floor(&self, r: Records<'_>, point: Vec3) -> i32;
    fn wreckage_motion(&self, amount: i32);
}

impl Graph {
    fn first(self, r: Records<'_>, actor: Actor) -> i32 {
        let [x, _, z] = actor.position(r);
        (0..self.count(r))
            .find(|&i| {
                let at = self.node(i) + POINT;
                half(r, at) == x >> 8 && half(r, at + 4) == z >> 8
            })
            .unwrap_or(-1)
    }
}

#[derive(Clone, Copy)]
pub struct Route<'a> {
    r: Records<'a>,
    base: u32,
    actor: Actor,
}

impl<'a> Route<'a> {
    pub fn new(r: Records<'a>, base: u32, actor: Actor) -> Self {
        Self { r, base, actor }
    }
    fn get(self, field: u32) -> i32 {
        half(self.r, self.base + field)
    }
    fn set(self, field: u32, value: i32) {
        self.r.set_u16(self.base + field, value as u16)
    }
    fn graph(self) -> Graph {
        Graph(self.r.u32(self.base))
    }
    fn flags(self) -> u32 {
        self.r.u32(self.base + FLAGS)
    }
    fn set_flags(self, value: u32) {
        self.r.set_u32(self.base + FLAGS, value)
    }
    fn progress(self) -> i32 {
        self.r.u32(self.base + PROGRESS) as i32
    }
    fn set_progress(self, value: i32) {
        self.r.set_u32(self.base + PROGRESS, value as u32)
    }
    fn speed(self) -> i32 {
        self.r.u32(self.actor.key() + SPEED) as i32
    }
    fn set_speed(self, speed: i32) {
        self.r.set_u32(self.actor.key() + SPEED, speed as u32)
    }
    fn reversing(self) -> bool {
        self.flags() & REVERSE != 0 && self.get(NEXT) == self.get(PREVIOUS)
    }

    pub fn start(self, host: &impl Services, config: u32, entry: u32) {
        let r = self.r;
        if entry == 0 {
            r.set_u32(self.base, 0);
            return;
        }
        self.actor.set_flags(r, self.actor.flags(r) | VEHICLE);
        let graph = Graph(r.u32(entry) + 12);
        r.set_u32(self.base, graph.0);
        let first = graph.first(r, self.actor);
        self.set(OLDER, first);
        self.set(PREVIOUS, first);
        for axis in [0, 2, 4] {
            self.set(ORIGIN + axis, half(r, graph.node(first) + POINT + axis));
        }
        let elevation = self.configure(config);
        let next = self.choose(host, self.get(PREVIOUS));
        self.set(CURRENT, next);
        self.set(NEXT, PENDING);
        if next < 0 {
            self.set_flags(self.flags() | STOP);
        }
        self.tangent(graph.node(next), false);
        self.initial_facing();
        r.set_u32(
            self.actor.key() + fields::Y,
            ((self.get(ORIGIN + 2) << 8) + elevation) as u32,
        );
    }

    fn configure(self, config: u32) -> i32 {
        let r = self.r;
        self.set_progress(0);
        r.set_u32(self.base + TARGET, 0);
        self.set(SELECTOR, half(r, config + 16));
        let flags = u32::from(r.u16(config));
        self.set_flags(flags);
        let flags = flags | (u32::from(r.u8(config + 18)) << 24);
        self.set_flags(flags);
        let elevation = half(r, config + 4);
        self.set(ALTITUDE, elevation);
        self.set_speed(0);
        // Authored rates are per 300 ticks. Only speed loses four bits
        // here. Acceleration and braking keep them until the tick.
        let rate = |offset| (half(r, config + offset) << 8) / 300;
        let speed = rate(2) >> 4;
        self.set(TARGET_SPEED, speed);
        self.set(LIMIT, speed);
        self.set(ACCEL, rate(8));
        self.set(DECEL, rate(10));
        self.set(FACTOR, half(r, config + 6));
        self.set(THRESHOLD, half(r, config + 12));
        self.set(RANGE, half(r, config + 14));
        self.set(TIMER, 0);
        self.clear_bank();
        if elevation > 0 && flags & ASCEND != 0 {
            0
        } else {
            elevation << 4
        }
    }

    /// The current node is the far endpoint. When planning early, measure
    /// the next segment from that point, even partway through this one.
    fn tangent(self, end: u32, upcoming: bool) {
        let (delta, length, vector) = if upcoming {
            (NEXT_DELTA, NEXT_LENGTH, self.base + NEXT_VECTOR)
        } else {
            (DELTA, LENGTH, self.actor.key() + DIRECTION)
        };
        for axis in [0, 2, 4] {
            let start = self.get(ORIGIN + axis) + if upcoming { self.get(DELTA + axis) } else { 0 };
            self.set(delta + axis, half(self.r, end + POINT + axis) - start);
        }
        // Reload the narrowed differences before measuring the slope.
        let line = packed(self.r, self.base + delta).map(|d| d << 8);
        let span = folded_length(line);
        self.set(length, span >> 8);
        let scale = reciprocal(span >> 1);
        store_vector(self.r, vector, line.map(|v| product(v, scale)));
    }

    pub fn plan(self, host: &impl Services, approaching: bool) {
        #[cfg(all(feature = "module-tests", not(test)))]
        if let Some(plan) = hooks().plan {
            plan(approaching.into());
        }
        let graph = self.graph();
        let next = self.choose(host, self.get(CURRENT));
        self.set(NEXT, next);
        if next < 0 {
            return;
        }
        self.tangent(graph.node(next), true);
        self.next_facing();
        if approaching {
            self.prepare_turn();
        } else {
            if self.flags() & LOCK_PITCH == 0 {
                self.set_pitch();
                self.pitch_vector();
            }
            if self.flags() & LOCK_YAW == 0 {
                self.set_yaw();
                self.yaw_vector();
            }
        }
    }
}

// Quantize the reciprocal before any multiply. The sign of a negative
// denominator affects these unsigned divisions through its bit pattern.
fn reciprocal(half: i32) -> i32 {
    0x8000_0000_u32.checked_div(half as u32).unwrap_or(0) as i32
}
