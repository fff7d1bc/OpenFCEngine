//! Class 26 combines an animated vehicle, one weapon and a route. The
//! weapon's current target and the route's saved attacker are independent.
use super::{Actor, messages};
use crate::actors::fields;
use crate::actors::fields::{BANDS, DAMAGE_KIND as KIND, HEALTH, MAX_HEALTH, SPEED};
use crate::{
    geometry::{Vec3, normalize},
    records::Records,
};
use core::array::from_fn;

mod movement;

use super::aiming::{CLOCK as ANIMATION, WEAPON as CADENCE};
const RANGE: u32 = CADENCE + 10;
const TARGET: u32 = CADENCE + 24;
const TARGET_ID: u32 = CADENCE + 28;
const CHARGES: u32 = CADENCE + 32;
const FRAME: u32 = ANIMATION + 12;
const ROUTE: u32 = 220;
const LIMIT: u32 = ROUTE + 48;
const DESIRED: u32 = ROUTE + 50;
const FLAGS: u32 = ROUTE + 60;
const GOAL: u32 = ROUTE + 66;
const CURRENT: u32 = ROUTE + 68;
const NEXT: u32 = ROUTE + 70;
const PREVIOUS: u32 = ROUTE + 72;
const ROUTE_YAW: u32 = ROUTE + 78;
const SAVED: u32 = ROUTE + 92;
const SAVED_ID: u32 = ROUTE + 96;
const BASE_SPEED: u32 = 344;
const STOP_DISTANCE: u32 = 346;
const YAW: u32 = 348;
const REQUESTED: u32 = 350;
const MODE: u32 = 351;
const OPTIONS: u32 = 352;
const ACTION: u32 = 354;
const GROUPS: u32 = 355;
const ATTACK: u32 = 356;
const SLOW: u32 = 357;
const FAST: u32 = 358;
const TURN: u32 = 359;

const DYING: u8 = 7;
const NO_RETREAT: u8 = 2;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Order {
    Pursue,
    Resume,
}

pub trait Events: super::aiming::Armed {
    fn drive(&self, elapsed: u32);
    fn pose(&self);
    fn effect(&self, code: u8, direction: Option<Vec3>);
    fn end(&self);
}

pub struct Patrol<'a, H> {
    pub r: Records<'a>,
    pub actor: Actor,
    pub host: H,
}

fn command(flags: u32, code: u32) -> u32 {
    (flags & !0x0f00_0000) | (code << 24)
}

fn keeps_action(requested: u8, attack: u8) -> bool {
    requested == attack || Some(requested) == attack.checked_add(1)
}

fn higher_priority(attacker: u8, incumbent: u8) -> bool {
    attacker & 15 > incumbent & 15
}

pub(crate) fn draw_groups(r: Records<'_>, actor: Actor) -> u8 {
    r.u8(actor.key() + GROUPS)
}

impl<H: Events> Patrol<'_, H> {
    fn key(&self) -> u32 {
        self.actor.key()
    }

    fn mode(&self) -> u8 {
        self.r.u8(self.key() + MODE)
    }

    pub fn dying(&self) -> bool {
        self.mode() == DYING
    }

    pub fn groups(&self) -> u8 {
        draw_groups(self.r, self.actor)
    }

    pub fn goal(&self) -> i16 {
        self.r.u16(self.key() + GOAL) as i16
    }

    pub fn initialize(&self, definition: impl FnOnce() -> u32) {
        let (r, a) = (self.r, self.key());
        r.set_u8(a + REQUESTED, 0);
        self.host.select(0, false);
        let profile = definition();
        let range = i32::from(r.u16(a + RANGE) as i16);
        r.set_u8(a + OPTIONS, r.u8(profile + 79));
        r.set_u8(a + MODE, r.u8(profile + 72));
        r.set_u8(a + ACTION, 0);
        r.set_u8(a + GROUPS, r.u8(profile + 73) | 1);
        r.set_u8(a + ATTACK, r.u8(profile + 74));
        r.set_u8(a + SLOW, r.u8(profile + 75));
        let speed = r.u16(a + LIMIT);
        r.set_u8(a + FAST, r.u8(profile + 76));
        r.set_u16(a + BASE_SPEED, speed);
        r.set_u8(a + TURN, r.u8(profile + 78));
        // Even a zero range advances the primary stream once.
        let draw = self.host.draw();
        let adjustment = draw.checked_rem((range >> 1) as u32).unwrap_or(0);
        r.set_u16(
            a + STOP_DISTANCE,
            (range as u32).wrapping_sub(adjustment) as u16,
        );
        if matches!(self.mode(), 0 | 3) {
            self.cruise();
        }
    }

    fn request(&self, clip: u8) -> bool {
        let (r, a) = (self.r, self.key());
        if r.u8(a + REQUESTED) == clip {
            return false;
        }
        let attack = r.u8(a + ATTACK);
        r.set_u8(a + REQUESTED, clip);
        r.set_u8(a + ACTION, u8::from(clip == attack));
        // Only the animation receives the random variation. Repeating
        // request 58 must leave both the stream and the remains intact.
        let mut selected = u32::from(clip);
        if clip == 58 {
            selected += self.host.draw() % 10;
            if selected == 67 {
                selected = 68;
            }
            if matches!(selected, 64..=66 | 68) {
                r.set_u32(a + 116, 0);
            }
        }
        self.host.select(selected, true);
        true
    }

    fn commands(&self) {
        let (r, a) = (self.r, self.key());
        messages::consume(r, self.actor, |message| {
            let arg = message.value(r);
            match message.command {
                90 => {
                    // The mode guard sees the newly written value.
                    r.set_u8(a + MODE, arg);
                    self.change(arg, None);
                }
                91 => {
                    let flags = r.u8(a + OPTIONS);
                    if arg == 0 {
                        r.set_u8(a + OPTIONS, flags | 254);
                        self.full_speed();
                    } else {
                        r.set_u8(a + OPTIONS, flags & 254);
                    }
                }
                _ => return false,
            }
            true
        });
    }

    fn target(&self, other: Actor) {
        let (r, a) = (self.r, self.key());
        r.set_u32(a + TARGET, other.key());
        r.set_u32(a + TARGET_ID, other.id(r));
    }

    fn accepts(&self, attacker: Actor, slot: u32) -> bool {
        let r = self.r;
        let old = r.u32(self.key() + slot);
        if old == 0 {
            return slot == SAVED;
        }
        higher_priority(r.u8(attacker.key() + KIND), r.u8(old + KIND))
    }

    pub fn react(&self, attacker: Actor) {
        let (r, a) = (self.r, self.key());
        let health = self.actor.health(r);
        if health < 0
            || (attacker.id(r) as i32) < 0
            || attacker.team(r) == r.u8(a + fields::TEAM)
            || r.u16(a + CHARGES) == 0
        {
            return;
        }
        let mode = self.mode();
        if mode == 4 {
            return;
        }
        if health < 5 && r.u8(a + OPTIONS) & NO_RETREAT == 0 {
            // Starting a retreat bypasses the weapon's current target.
            // Further hits compete with the separately saved attacker.
            if mode == 2 && !self.accepts(attacker, SAVED) {
                return;
            }
            r.set_u8(a + MODE, 2);
            r.set_u32(a + FLAGS, command(r.u32(a + FLAGS), 10));
            r.set_u32(a + SAVED, attacker.key());
            r.set_u16(a + GOAL, attacker.number(r) & 0x7fff);
            r.set_u32(a + SAVED_ID, attacker.id(r));
            self.full_speed();
        } else if mode == 0 {
            self.change(1, Some(attacker));
        } else if mode == 1 && self.accepts(attacker, TARGET) {
            self.target(attacker);
        }
    }

    fn direction(&self) -> Option<Vec3> {
        let r = self.r;
        let killer = self.actor.killer(r)?;
        if !matches!(killer.class(r), 1 | 18)
            || r.u32(self.key() + fields::KILLER) & 0x4000_0000 != 0
        {
            return None;
        }
        let center = self.actor.shape().center(r);
        let source = killer.shape().center(r);
        Some(normalize(r, from_fn(|i| center[i].wrapping_sub(source[i]))))
    }

    fn finish(&self, direction: Option<Vec3>) {
        let (r, a) = (self.r, self.key());
        let code = self
            .actor
            .effect_group(r)
            .and_then(|group| group.patrol_death(r))
            .unwrap_or(91);
        // Only a directed request can still see the actor's effect selector.
        if direction.is_none() {
            r.set_u8(a + BANDS, 0);
        }
        self.host.effect(code, direction);
        if direction.is_some() {
            r.set_u8(a + BANDS, 0);
        }
        self.host.end();
    }

    pub fn stop(&self) {
        let (r, a) = (self.r, self.key());
        if let Some(direction) = self.direction() {
            return self.finish(Some(direction));
        }
        match self.actor.impact_channels(r) {
            0 if i32::from(self.actor.health(r)) <= -4 * i32::from(self.actor.max_health(r)) => {
                return self.finish(None);
            }
            8 => {
                self.actor.set_flags(r, self.actor.flags(r) | 1);
                r.set_u8(a + MODE, DYING);
                self.request(42);
                self.host.effect(210, None);
                return;
            }
            4 => {
                self.request(match self.host.draw() & 3 {
                    0 => 66,
                    1 => 68,
                    _ => 65,
                });
            }
            _ => {}
        }
        self.change(DYING, None);
    }

    fn normal_cycle(&self) -> bool {
        self.r.u8(self.key() + ACTION) == 0 && !matches!(self.mode(), DYING | 8)
    }

    fn bounds(&self) {
        self.host.bounds(self.r.u16(self.key() + FRAME) as i16);
    }

    fn advance(&self, elapsed: u32) -> u32 {
        let (r, a) = (self.r, self.key());
        let clip = r.u8(a + REQUESTED);
        if r.u8(a + ACTION) != 0 && !keeps_action(clip, r.u8(a + ATTACK)) {
            r.set_u8(a + ACTION, 0);
        }
        let rate = if clip == r.u8(a + TURN) {
            21
        } else if self.normal_cycle() {
            r.u32(a + SPEED)
        } else {
            1
        };
        self.host.step(elapsed.wrapping_mul(rate))
    }

    pub fn tick(&self, elapsed: u32) -> Option<Order> {
        let (r, a) = (self.r, self.key());
        self.commands();
        // Ignore the completion bit and compare the entire remaining
        // word. A higher occupied slot suppresses the low six-bit event.
        let mut events = self.advance(elapsed) >> 1;
        while events != 0 {
            match events {
                1 if self.host.cadence(elapsed, false) => {
                    let attack = r.u8(a + ATTACK);
                    r.set_u8(a + ACTION, 2);
                    self.host.select(u32::from(attack) + 1, true);
                }
                2 => {
                    r.set_u8(a + ACTION, 1);
                    self.host.fire();
                }
                3 => {
                    self.host.end();
                    return None;
                }
                _ => {}
            }
            events >>= 6;
        }
        self.bounds();
        if self.normal_cycle() {
            self.host.cadence(elapsed, true);
        }
        if self.dying() {
            None
        } else {
            self.travel(elapsed)
        }
    }
}

#[cfg(test)]
mod tests;
