//! Shared aircraft state. Movement and firing track independent targets.
//! An unsuccessful search and a tick without a search have different effects.
#![forbid(unsafe_code)]
use crate::actors::fields::{DIRECTION, POSITION};
use crate::actors::{Actor, SESSION, class::CAPTAIN, selection::Center};
use crate::records::Records;

mod captain;
mod motion;
mod setup;
pub mod strategy;

#[cfg(not(test))]
use crate::actors_ffi::vitals;
#[cfg(test)]
use crate::animation as playback;
use crate::contacts::{store_vector, vector};
use crate::geometry::Vec3;
#[cfg(not(test))]
use crate::playback;
use crate::targeting::search::Query;
#[cfg(test)]
use crate::vitals;

/// Effects that can re-enter simulation while an aircraft is being updated.
/// Do not hold a borrowed record or a cached state pointer across them.
pub trait Airspace {
    fn draw(&self) -> u32;
    fn find(&self, actor: Actor, query: Query) -> Option<Actor>;
    fn floor(&self, position: u32) -> i32;
    fn height(&self, position: u32) -> i32;
    fn arm(&self, source: u32, controller: u32);
    fn service(&self, controller: u32, elapsed: u32, actor: Actor);
    fn impact(&self, actor: Actor, selector: u8, mask: u16);
    fn script(&self, actor: Actor, program: u32);
    fn retire(&self, pickup: Actor);
}

const SPEED: u32 = 244;
const STEERING: u32 = 248;
const CADENCE: u32 = 160;
const TARGET: u32 = 200;
const SAVED_ID: u32 = 204;

const ORIGIN: u32 = 208;
const GOAL: u32 = 220;
const BANK: u32 = 232;
const MOVEMENT: u32 = 250;
const OPTIONS: u32 = 251;
const PURSUIT_INTERVAL: u32 = 252;
const HOME_INTERVAL: u32 = 254;
const MOVEMENT_TIMER: u32 = 256;
const SEARCH_TIMER: u32 = 258;
const SEARCH_MODE: u32 = 260;
const SEARCH_FIELD: u32 = 261;
const SEARCH_VALUE: u32 = 262;
const SEARCH_RANGE: u32 = 264;
const PROXIMITY: u32 = 266;
const LIMIT_Z: u32 = 268;
const LIMIT_X: u32 = 270;
const LOWER: u32 = 272;
const UPPER: u32 = 274;
const HEIGHT: u32 = 276;
const RETREAT: u32 = 278;
const UPPER_SCALE: u32 = 280;
const LOWER_SCALE: u32 = 284;
const ANIMATION: u32 = 288;
pub const STATE: u32 = 308;

const NORMAL: u8 = 0;
const RETURNING: u8 = 1;
const FALLING: u8 = 3;
const RISING: u8 = 4;
pub(crate) const WAIT_RESET: u8 = 5;
use crate::actors::CAPTAIN as CAPTAIN_ACTOR;

// The captain stores a second set of goals and two extra weapon controllers.
const HOME: u32 = 12;
const COUNTDOWN: u32 = 24;
const MODE: u32 = 26;
const OTHER_TEAM: u32 = 27;
const POLICY: u32 = 28;
const SAVED_MOVEMENT: u32 = 29;
const THRESHOLD: u32 = 30;
const SAVED_STEERING: u32 = 32;
const SAVED_SPEED: u32 = 36;
const FIRST_GUN: u32 = 80;
const SECOND_GUN: u32 = 120;
const METER: u32 = 160;
const LEVEL: u32 = 76;
const EVENT: u32 = 224;
const PATROL: u8 = 0;
const ESCORT: u8 = 1;
const DEFEND: u8 = 2;

#[derive(Clone, Copy)]
pub struct Aircraft<'a> {
    pub r: Records<'a>,
    pub actor: Actor,
}

impl Aircraft<'_> {
    fn key(self) -> u32 {
        self.actor.key()
    }

    fn state(self) -> u32 {
        self.r.u32(self.key() + STATE)
    }

    fn is_captain(self) -> bool {
        self.actor.class(self.r) == CAPTAIN
    }

    pub fn movement(self) -> u8 {
        self.r.u8(self.key() + MOVEMENT)
    }

    fn half(self, offset: u32) -> i32 {
        i32::from(self.r.u16(self.key() + offset) as i16)
    }

    fn word(self, offset: u32) -> i32 {
        self.r.u32(self.key() + offset) as i32
    }

    fn point(self, offset: u32) -> Vec3 {
        vector(self.r, self.key() + offset)
    }

    fn store(self, offset: u32, value: Vec3) {
        store_vector(self.r, self.key() + offset, value);
    }

    fn clips(self) -> u32 {
        self.r.u32(self.r.u32(self.actor.shape().key()) + 16)
    }

    fn team(self) -> u8 {
        self.actor.team(self.r)
    }

    fn mode(self) -> u8 {
        self.r.u8(self.state() + MODE)
    }

    fn session(self) -> u32 {
        self.r.u32(SESSION)
    }

    fn field(self, offset: u32) -> u32 {
        self.r.u32(self.session() + offset)
    }

    fn amount(self, offset: u32) -> i32 {
        self.field(offset) as i32
    }

    fn event(self, event: u32) {
        self.r.set_u32(self.session() + EVENT, event)
    }

    fn course(self) -> Option<Actor> {
        Actor::at(self.r.u32(self.key() + TARGET))
    }

    fn aim(self) -> Option<Actor> {
        Actor::at(
            self.r
                .u32(self.key() + CADENCE + crate::weapons::cadence::TARGET),
        )
    }
}

fn countdown(r: Records<'_>, timer: u32, elapsed: u32) -> i16 {
    let left = r.u16(timer).wrapping_sub(elapsed as u16);
    r.set_u16(timer, left);
    left as i16
}

fn range(r: Records<'_>, actor: Actor, position: u32) -> i32 {
    let center = |p: u32| Center {
        x: r.u32(p),
        z: r.u32(p + 8),
    };
    center(actor.key() + POSITION).distance(center(position))
}

pub enum Search {
    Waiting,
    Completed(Option<Actor>),
}

pub fn track(r: Records<'_>, plane: Actor, search: Search, home: impl FnOnce(Actor)) {
    let key = plane.key();
    assert!(r.readable(key, 308));
    match search {
        Search::Completed(found) => {
            // Publish the key before sampling its full identity. A miss
            // clears just the key, leaving the last good identity intact.
            r.set_u32(key + TARGET, found.map_or(0, Actor::key));
            if let Some(target) = found {
                assert!(r.readable(target.key(), 12));
                r.set_u32(key + SAVED_ID, target.id(r));
            }
        }
        Search::Waiting => {
            let Some(target) = Actor::at(r.u32(key + TARGET)) else {
                return;
            };
            // A recycled slot can have the same low word. Tags and even a
            // zero ID participate, independently of active-list eligibility.
            if r.readable(target.key(), 12) && target.id(r) == r.u32(key + SAVED_ID) {
                return;
            }
            // The first home choice sees the old key. A second choice on
            // movement expiry later in this tick must see an empty link.
            let owner = plane.id(r);
            home(plane);
            assert!(r.readable(key, 308) && plane.id(r) == owner);
            r.set_u32(key + TARGET, 0);
        }
    }
}

#[cfg(test)]
mod tests;
