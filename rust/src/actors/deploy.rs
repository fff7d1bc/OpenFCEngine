//! Class 27 travels along an authored world-space path. While exposed,
//! its weapon can turn independently. Retraction restores the saved path.
use super::{
    Actor,
    aiming::{self, Armed, CLOCK, FRAME, TARGET, WEAPON, signed},
    messages,
};
use crate::actors::fields::{DIRECTION, HEALTH, SPEED};
use crate::{
    contacts::{store_vector, vector},
    geometry::{Vec3, folded_length, product, world_axes},
    records::Records,
    terrain::layer_rank,
    weapons::cadence,
};

#[cfg(test)]
mod tests;

pub const BYTES: u32 = 276;
const FILTER: u32 = WEAPON + 4;
const DESCRIPTOR: u32 = CLOCK + 4;
const CLIP: u32 = CLOCK + 17;
const STATE: u32 = 220;
const FLAGS: u32 = 221;
const HIDDEN_PERIOD: u32 = 222;
const EXPOSED_PERIOD: u32 = 224;
const COUNTDOWN: u32 = 226;
const YAW: u32 = 228;
const ANIM_RATE: u32 = 230;
const RATE: u32 = 232;
const PROGRESS: u32 = 236;
const LENGTH: u32 = 240;
const ANCHOR: u32 = 244;
const PATH: u32 = 256;
const CLIPS: u32 = 268;
const ATTACK: u32 = CLIPS + 4;
const GROUPS: u32 = CLIPS + 5;
const DEATH: u32 = CLIPS + 6;
const CHANNEL: u32 = 275;

const MANUAL: u8 = 1;
const CONCEAL: u8 = 2;
const TRACK: u8 = 4;
const START_FAR: u8 = 8;
const SPIN: u8 = 16;
const NO_JITTER: u8 = 32;
const SAVE_CHANNEL: u8 = 64;
const WAIT_FOR_FRAME: u8 = 128;

const HIDDEN: u8 = 0;
const EXTENDING: u8 = 1;
const EXPOSED: u8 = 2;
const RETRACTING: u8 = 3;
const DYING: u8 = 4;
const FINISHED: u8 = 5;

pub trait Events: Armed {
    fn ranked(&self, point: Vec3, rank: i32) -> i32;
    fn initialize(&self, header: u32);
    fn silence(&self, voice: i8);
}

pub struct Deployment<'a, H> {
    pub r: Records<'a>,
    pub actor: Actor,
    pub host: H,
}

fn period(units: i32) -> u16 {
    (units * 4096 / 218 + 1) as u16
}

fn interval(elapsed: u32, rate: u8) -> u32 {
    if rate == 0 {
        elapsed
    } else {
        (elapsed.wrapping_mul(rate.into()) as i32 / 16) as u32
    }
}

// Halve the span before division, even at an odd endpoint. With a one-unit
// span the raw scale keeps its sign bit when passed to the fixed product.
fn fraction(distance: i32, span: i32) -> i32 {
    if span <= 0 {
        return 65536;
    }
    let divisor = (span as u32 >> 1).max(1);
    product((0x8000_0000u32 / divisor) as i32, distance)
}

pub(crate) fn draw_groups(r: Records<'_>, actor: Actor) -> u8 {
    r.u8(actor.key() + GROUPS)
}

impl<H: Events> Deployment<'_, H> {
    fn key(&self) -> u32 {
        self.actor.key()
    }
    fn flags(&self) -> u8 {
        self.r.u8(self.key() + FLAGS)
    }
    fn state(&self) -> u8 {
        self.r.u8(self.key() + STATE)
    }
    fn animations(&self) -> u32 {
        self.r.u32(self.r.u32(self.actor.shape().key()) + 16)
    }
    pub fn groups(&self) -> u8 {
        draw_groups(self.r, self.actor)
    }

    fn path(&self, def: u32) {
        let (r, a) = (self.r, self.key());
        // The definition orders travel as Z, X, Y.
        let mut travel = [60, 62, 58].map(|i| signed(r, def + i) << 4);
        store_vector(r, a + DIRECTION, travel);
        let mut anchor = vector(r, a + 80);
        if self.flags() & START_FAR != 0 {
            for i in 0..3 {
                anchor[i] = anchor[i].wrapping_add(travel[i]);
                travel[i] = travel[i].wrapping_neg();
            }
            self.actor.shape().set_origin(r, anchor);
            store_vector(r, a + DIRECTION, travel);
        }
        store_vector(r, a + ANCHOR, anchor);
        r.set_u32(a + PROGRESS, 0);
        store_vector(r, a + PATH, travel);
        r.set_u32(a + LENGTH, folded_length(travel) as u32);
    }

    pub fn initialize(&self, def: u32) {
        let (r, a) = (self.r, self.key());
        let rank = layer_rank(r.u8(def + 53) as i8);
        let ground = self.host.ranked(vector(r, a + 80), rank);
        let y = ground.wrapping_add(signed(r, def + 54) << 4);
        r.set_u32(a + 84, y as u32);
        r.set_u16(a + YAW, r.u16(def + 56));
        self.actor
            .shape()
            .set_basis(r, world_axes(r, signed(r, def + 56), 0, 0));
        let rate = signed(r, def + 64) * 16 / 300;
        r.set_u32(a + RATE, rate as u32);
        if rate == 0 && signed(r, def + 64) > 0 {
            r.set_u32(a + RATE, 1);
        }
        r.set_u32(a + SPEED, 0);
        r.set_u8(a + FLAGS, r.u8(def + 52));
        let delay = period(signed(r, def + 66));
        r.set_u16(a + COUNTDOWN, delay);
        r.set_u16(a + HIDDEN_PERIOD, delay);
        r.set_u16(a + EXPOSED_PERIOD, period(signed(r, def + 68)));
        r.set_u8(a + FLAGS, r.u8(def + 52));
        r.set_u8(a + ANIM_RATE, 0);
        for i in 0..7 {
            let code = r.u8(def + 70 + i);
            r.set_u8(a + CLIPS + i, code | u8::from(i == 5));
        }
        self.path(def);
        r.set_u8(a + STATE, HIDDEN);
        if self.flags() & CONCEAL != 0 {
            self.actor.set_flags(r, self.actor.flags(r) | 128);
        }
        let header = self.animations();
        if header != 0 {
            self.host.initialize(header);
        }
        cadence::initialize(r, def + 36, a + WEAPON);
        if self.flags() & SAVE_CHANNEL != 0 {
            let channel = r.u8(a + 33);
            r.set_u8(a + 33, 0);
            r.set_u8(a + CHANNEL, channel);
        }
    }

    fn change(&self, next: u8) {
        let (r, a) = (self.r, self.key());
        let previous = self.state();
        if previous == next {
            return;
        }
        let flags = self.flags();
        if flags & CONCEAL != 0 && (previous == HIDDEN || next == HIDDEN) {
            let mask = self.actor.flags(r);
            self.actor.set_flags(
                r,
                if next == HIDDEN {
                    mask | 129
                } else {
                    mask & !129
                },
            );
        }
        if previous == EXPOSED && flags & (SPIN | TRACK) != 0 {
            store_vector(r, a + DIRECTION, vector(r, a + PATH));
        }
        if self.animations() != 0 {
            let index = match next {
                HIDDEN => 0,
                EXTENDING => 1,
                EXPOSED => 3,
                RETRACTING => 2,
                _ => unreachable!(),
            };
            self.host
                .select(r.u8(a + CLIPS + index).into(), next == EXPOSED);
        }
        r.set_u8(a + STATE, next);
        if matches!(next, EXTENDING | RETRACTING) {
            let speed = r.u32(a + RATE) as i32;
            r.set_u16(a + COUNTDOWN, 18000);
            r.set_u32(a + SPEED, speed.max(0) as u32);
            return;
        }
        let field = if next == HIDDEN {
            HIDDEN_PERIOD
        } else {
            EXPOSED_PERIOD
        };
        let mut duration = signed(r, a + field).max(0) as u32;
        // A one-tick exposed delay consumes a draw even without a remainder.
        if duration != 0 && self.flags() & NO_JITTER == 0 && (next == EXPOSED || duration > 1) {
            let draw = self.host.draw();
            if duration > 1 {
                duration += draw % (duration >> 1);
            }
        }
        r.set_u16(a + COUNTDOWN, duration as u16);
        r.set_u32(a + SPEED, 0);
    }

    fn commands(&self) {
        let (r, a) = (self.r, self.key());
        messages::consume(r, self.actor, |message| {
            let value = message.value(r);
            match message.command {
                85 => match (value != 0, self.state()) {
                    (true, HIDDEN | RETRACTING) => self.change(EXTENDING),
                    (false, EXTENDING | EXPOSED) => self.change(RETRACTING),
                    _ => {}
                },
                86 => r.set_u8(a + ANIM_RATE, value),
                _ => return false,
            }
            true
        });
    }

    fn sound(&self) {
        let (r, a) = (self.r, self.key());
        if self.flags() & SAVE_CHANNEL == 0 {
            return;
        }
        let channel = r.u8(a + CHANNEL);
        if matches!(self.state(), EXTENDING | RETRACTING) {
            r.set_u8(a + 33, channel);
        } else if channel != 0 && self.actor.flags(r) & 0x400000 != 0 {
            self.host.silence(r.u8(a + 34) as i8);
            let flags = self.actor.flags(r);
            r.set_u8(a + 33, 0);
            self.actor.set_flags(r, flags & !0x400000);
        }
    }

    fn travel(&self, elapsed: u32, retract: bool) {
        let (r, a) = (self.r, self.key());
        let rate = r.u32(a + RATE) as i32;
        if rate <= 0 {
            let packet = self.host.step(elapsed);
            if matches!(self.state(), EXTENDING | RETRACTING) && packet & 1 != 0 {
                r.set_u16(a + COUNTDOWN, 0);
            }
            return;
        }
        let position = r.u32(a + PROGRESS) as i32;
        let span = r.u32(a + LENGTH) as i32;
        let step = rate.wrapping_mul(elapsed as i32);
        let mut next = if retract {
            position.wrapping_sub(step)
        } else {
            position.wrapping_add(step)
        };
        // Exact landing leaves the timer running through this tick.
        let crossed = if retract { next < 0 } else { next > span };
        if crossed {
            next = if retract { 0 } else { span };
            r.set_u16(a + COUNTDOWN, 0);
        }
        r.set_u32(a + PROGRESS, next as u32);
        let scale = fraction(next, span);
        let base = vector(r, a + ANCHOR);
        let path = vector(r, a + PATH);
        self.actor.shape().set_origin(
            r,
            core::array::from_fn(|i| base[i].wrapping_add(product(path[i], scale))),
        );
        if self.animations() != 0 {
            self.host.step(next.wrapping_sub(position).unsigned_abs());
        }
    }

    fn aim(&self, elapsed: u32) {
        let (r, a) = (self.r, self.key());
        let flags = self.flags();
        let wanted = if flags & SPIN != 0 {
            (i32::from(r.u16(a + YAW)) - 2048) & 4095
        } else if flags & TRACK != 0
            && let Some(target) = Actor::at(r.u32(a + TARGET))
        {
            aiming::angles(r, aiming::offset(r, self.actor, target), false).0
        } else {
            return;
        };
        let current = signed(r, a + YAW);
        if current == wanted {
            return;
        }
        let yaw = aiming::advance(current, wanted, (elapsed << 3) as i32);
        r.set_u16(a + YAW, yaw as u16);
        let basis = world_axes(r, yaw, 0, 0);
        self.actor.shape().set_basis(r, basis);
        self.actor.shape().refresh_center(r);
        store_vector(r, a + DIRECTION, basis[2]);
    }

    fn play(&self, elapsed: u32) -> u32 {
        self.host
            .step(interval(elapsed, self.r.u8(self.key() + ANIM_RATE)))
    }

    fn attack(&self, elapsed: u32) {
        let (r, a) = (self.r, self.key());
        if self.animations() == 0 {
            self.host.cadence(elapsed, true);
        } else {
            let event = (self.play(elapsed) >> 1) & 63;
            if r.u32(a + WEAPON) != 0 {
                match event {
                    2 => self.host.fire(),
                    1 if signed(r, a + COUNTDOWN) > 0
                        && r.u8(a + CLIP) != r.u8(a + ATTACK)
                        && self.host.cadence(elapsed, false) =>
                    {
                        self.host.select(r.u8(a + ATTACK).into(), true);
                    }
                    _ => {}
                }
            }
        }
        self.aim(elapsed);
    }

    fn detect(&self, elapsed: u32) {
        let (r, a) = (self.r, self.key());
        let saved = vector(r, a + 80);
        let path = vector(r, a + PATH);
        self.actor
            .shape()
            .set_origin(r, core::array::from_fn(|i| saved[i].wrapping_add(path[i])));
        let filter = r.u16(a + FILTER);
        r.set_u16(a + FILTER, filter & !7);
        if !self.host.cadence(elapsed, false) {
            r.set_u16(a + COUNTDOWN, 0);
        } else {
            if self.flags() & WAIT_FOR_FRAME != 0 {
                let clip = r.u32(a + DESCRIPTOR);
                // Keep both the deployed position and updated filter
                // until the clip reaches its last frame.
                if r.u16(a + FRAME) != r.u16(clip + 6) {
                    return;
                }
            }
            self.change(EXTENDING);
        }
        r.set_u16(a + FILTER, r.u16(a + FILTER) | (filter & 7));
        self.actor.shape().set_origin(r, saved);
    }

    fn advance(&self, elapsed: u32) {
        let (r, a) = (self.r, self.key());
        self.commands();
        let left = r.u16(a + COUNTDOWN) as i16;
        if self.flags() & MANUAL != 0 && left > 0 {
            return;
        }
        let left = left.wrapping_sub(elapsed as i16);
        r.set_u16(a + COUNTDOWN, left as u16);
        if left > 0 {
            return;
        }
        match self.state() {
            HIDDEN => self.detect(elapsed),
            EXTENDING => self.change(EXPOSED),
            EXPOSED if r.u8(a + CLIP) != r.u8(a + ATTACK) => self.change(RETRACTING),
            RETRACTING => self.change(HIDDEN),
            _ => {}
        }
    }

    pub fn tick(&self, elapsed: u32) {
        let (r, a) = (self.r, self.key());
        if self.state() == DYING {
            let packet = self.host.step(elapsed);
            self.host.bounds(r.u16(a + FRAME) as i16);
            if packet & !1 == 6 {
                r.set_u16(a + HEALTH, u16::MAX);
                r.set_u8(a + STATE, FINISHED);
            }
            return;
        }
        self.advance(elapsed);
        match self.state() {
            HIDDEN if self.animations() != 0 => {
                self.play(elapsed);
            }
            EXTENDING => self.travel(elapsed, false),
            RETRACTING => self.travel(elapsed, true),
            EXPOSED => self.attack(elapsed),
            _ => {}
        }
        if self.animations() != 0 {
            self.host.bounds(r.u16(a + FRAME) as i16);
        }
        self.actor.shape().refresh_center(r);
        self.sound();
    }

    pub fn stop(&self) -> bool {
        let (r, a) = (self.r, self.key());
        match self.state() {
            DYING => return true,
            FINISHED => return false,
            _ => {}
        }
        if self.animations() == 0 {
            return false;
        }
        let code = r.u8(a + DEATH);
        if code == 255 {
            return false;
        }
        self.host.select(code.into(), true);
        let flags = self.actor.flags(r);
        let selector = self.actor.effect_selector(r);
        self.actor.set_flags(r, flags | 1);
        let mask = self.actor.impact_channels(r);
        r.set_u16(a + HEALTH, 1);
        r.set_u8(a + STATE, DYING);
        self.host.impact(selector, mask);
        true
    }
}
