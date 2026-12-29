//! Walkable actors register with terrain. A fixed surface places itself
//! once. A lift visits up to three stops. A moving platform has separate
//! endpoints and can also move without providing a floor.
use super::{Actor, Records, messages};
use crate::actors::fields::{BASIS, CHANNEL, VOICE, X, Y, Z};
use crate::{
    contacts::{store_vector, vector},
    geometry::{Vec3, world_axes},
    terrain,
};

mod lift;
mod motion;

use crate::actors::storage::CHANNEL_ACTIVE;

pub trait Services {
    fn height(&self, r: Records<'_>, point: Vec3) -> i32;
    fn ranked(&self, r: Records<'_>, point: Vec3, rank: i32) -> i32;
    fn stop(&self, voice: i8);
    fn sound(&self, code: u8, x: i32, z: i32);
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Surface {
    Moving,
    Lift,
    Fixed,
}

impl Surface {
    pub fn size(self) -> u32 {
        match self {
            Self::Moving => 196,
            Self::Lift => 208,
            Self::Fixed => 164,
        }
    }

    pub fn initialize(self, r: Records<'_>, host: &impl Services, actor: Actor, definition: u32) {
        match self {
            Self::Moving => motion::initialize(r, host, actor, definition),
            Self::Lift => lift::initialize(r, host, actor, definition),
            Self::Fixed => {
                const MATERIAL: u32 = 160;
                let key = actor.key();
                let yaw = half(r, definition + 36);
                let pitch = half(r, definition + 38);
                actor.shape().set_basis(r, world_axes(r, yaw, pitch, 0));
                let base = host.height(r, vector(r, key + X));
                let height = base.wrapping_add(half(r, definition + 40) << 4);
                r.set_u32(key + Y, height as u32);
                let material = r.u8(definition + 42);
                r.set_u8(key + MATERIAL, material);
                terrain::register_support(r, actor, material);
                actor.shape().refresh_center(r);
            }
        }
    }

    pub fn tick(self, r: Records<'_>, host: &impl Services, actor: Actor, elapsed: u32) {
        match self {
            Self::Moving => motion::tick(r, host, actor, elapsed),
            Self::Lift => lift::tick(r, host, actor, elapsed),
            Self::Fixed => (),
        }
    }

    pub fn contact(self, r: Records<'_>, actor: Actor) {
        if self == Self::Lift {
            lift::contact(r, actor);
        }
    }

    pub fn release(self, r: Records<'_>, actor: Actor) {
        if self != Self::Moving || motion::supports(r, actor) {
            terrain::unregister_support(r, actor);
        }
    }
}

fn half(r: Records<'_>, at: u32) -> i32 {
    i32::from(r.u16(at) as i16)
}

// Stopping the loop may publish new flags, a new stop sound or a
// different position. The arrival sound uses those live values.
fn stop_loop(r: Records<'_>, host: &impl Services, actor: Actor) {
    host.stop(r.u8(actor.key() + VOICE) as i8);
    actor.set_flags(r, actor.flags(r) & !CHANNEL_ACTIVE);
}

fn arrival(r: Records<'_>, host: &impl Services, actor: Actor, offset: u32) {
    let key = actor.key();
    let sound = r.u8(key + offset);
    if sound != 0 {
        host.sound(sound, r.u32(key + X) as i32, r.u32(key + Z) as i32);
    }
}

#[cfg(test)]
mod tests;
