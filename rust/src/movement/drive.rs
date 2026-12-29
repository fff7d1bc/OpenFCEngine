//! A movement update samples the command once, then advances zero or more
//! fixed steps. The pilot selected at entry owns velocity and floor history.
//! A callback can change the live pilot used by the next surface or shove.
use super::{
    Actor, HISTORY, INDEX, PLAYER_COUNT, PROFILE, PUSH, Records, TURN, Vec3, World, add, resolve,
    store_vector,
};
use crate::actors::fields::{DIRECTION, MAX_HEALTH, POSITION, SPEED};
use crate::actors::pilots::{FORM, HEADING, JUMP_FLAGS, PROXY};
use crate::contacts::vector;
use crate::geometry::{guidance, sincos};

mod controls;
mod forces;
pub(crate) use forces::SEPARATION;
mod form;
mod ground;
mod hover;
mod reset;
#[cfg(all(feature = "module-tests", not(test)))]
pub use reset::clear_transients;
mod surface;
mod walk;

use crate::input::Actions;
use controls::Mode;
pub use form::{FormServices, Motion};

const FACING: u32 = 160;
const FLAGS: u32 = 185;
const MODE: u32 = 187;
const HEIGHT: u32 = 242;

const REQUESTED_FORM: u32 = 765;
const STEERING: u32 = 194;
const HOVER_IDLE: u32 = 220;
const LOST: u32 = 222;
const BLOCKED: u32 = 326;
const TRACTION: u32 = 327;
const VELOCITY: u32 = 348;
const NORMAL: u32 = 360;
const BOX: u32 = 0x2dc;

const AIRBORNE: u8 = 1;
const LANDED: u8 = 2;
const REDUCE_LIFT: u8 = 8;
const STEEP: u8 = 64;
const USING: u8 = 128;

pub struct Ground {
    pub height: i32,
    pub material: u32,
    pub support: Option<Actor>,
}

#[derive(Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum Transition {
    Continue,
    EndClip,
    StartJump,
}

/// The proxy and body have distinct animation records. During the
/// transformation the body owns both calls to advance the animation.
#[derive(Clone, Copy)]
pub enum Track {
    Body(Actor),
    Proxy(Actor),
}

impl Track {
    pub fn key(self) -> u32 {
        match self {
            Self::Body(actor) => actor.key() + 200,
            Self::Proxy(actor) => actor.key() + 160,
        }
    }

    fn frame(self, r: Records<'_>) -> i16 {
        r.u16(self.key() + 12) as i16
    }
}

#[derive(Clone, Copy)]
pub enum Selection {
    Movement,
    Forward,
    Reverse,
}

pub trait Services: World {
    fn floor(&mut self, point: Vec3, normal: Option<&mut Vec3>, material: bool) -> Ground;
    fn ceiling(&mut self, start: Vec3, end: Vec3) -> bool;
    fn yaw(&mut self, platform: Actor, handler: u32) -> u32;
    fn impact(&mut self, player: Actor, id: u32, amount: u16);
    fn select(&mut self, track: Track, clip: u8, selection: Selection);
    fn advance(&mut self, actor: Actor, track: Track, rate: u32, transition: Transition) -> u32;
    fn bounds(&mut self, actor: Actor, frame: i16);
    fn sound(&mut self, actor: Actor, event: u32);
    fn follow(&mut self, actor: Actor, event: u32);
}

#[derive(Clone, Copy)]
pub struct Driver<'a> {
    r: Records<'a>,
    body: Actor,
    pilot: u32,
}

impl<'a> Driver<'a> {
    pub fn new(r: Records<'a>, body: Actor) -> Self {
        Self {
            r,
            body,
            pilot: r.u32(body.key() + PROFILE),
        }
    }

    fn live(&self) -> u32 {
        self.r.u32(self.body.key() + PROFILE)
    }
    fn flags(&self) -> u8 {
        self.r.u8(self.body.key() + FLAGS)
    }
    fn set_flags(&self, flags: u8) {
        self.r.set_u8(self.body.key() + FLAGS, flags);
    }
    fn mode(&self) -> Mode {
        Mode(self.r.u8(self.body.key() + MODE))
    }
    fn set_mode(&self, mode: Mode) {
        self.r.set_u8(self.body.key() + MODE, mode.0);
    }
    fn position(&self) -> Vec3 {
        vector(self.r, self.body.key() + POSITION)
    }
    fn velocity(&self) -> Vec3 {
        vector(self.r, self.pilot + VELOCITY)
    }
    fn normal(&self) -> Vec3 {
        vector(self.r, self.pilot + NORMAL)
    }
    fn traction(&self) -> i32 {
        i32::from(self.r.u8(self.live() + TRACTION) as i8)
    }
    fn heading(&self) -> u16 {
        self.r.u16(self.body.key() + HEADING)
    }
    fn face(&self, heading: u16) {
        let heading = heading & 4095;
        let (sine, cosine) = sincos(self.r, heading);
        let key = self.body.key();
        self.r.set_u16(key + HEADING, heading);
        self.r.set_u32(key + FACING, sine as u32);
        self.r.set_u32(key + FACING + 8, cosine as u32);
    }

    // Consume a queued deflection after steering. The surface tests
    // use a signed halfword before the result wraps to one turn.
    fn turn(&self, amount: i32, requested: Mode, walking: bool) {
        let mut heading = self.heading().wrapping_add(amount as u16);
        let queued = self.body.key() + TURN;
        let wall = self.r.u8(queued);
        if wall != 0 {
            let mode = self.mode();
            if mode != requested && (mode.travel() || walking && mode == Mode::RUN_RISE) {
                self.set_mode(Mode::IDLE);
            }
            heading = surface::deflect(heading, wall & 7);
            self.r.set_u8(queued, 0);
        }
        self.face(heading);
        self.r.set_u32(self.body.key() + FACING + 4, 0);
    }

    fn publish(&self) {
        let (length, direction) = guidance(self.velocity());
        let speed = length >> 11;
        let key = self.body.key();
        self.r.set_u32(key + SPEED, speed as u32);
        let direction = if speed == 0 {
            vector(self.r, key + FACING)
        } else {
            direction
        };
        store_vector(self.r, key + DIRECTION, direction);
    }

    pub fn walk(&self, world: &mut impl Services, steps: i32, actions: u32) -> u32 {
        walk::update(*self, world, steps, Actions(actions))
    }
    pub fn hover(&self, world: &mut impl Services, elapsed: u32, steps: i32, actions: u32) -> u32 {
        hover::update(*self, world, elapsed, steps, Actions(actions))
    }
}

#[cfg(test)]
mod tests;
