//! Projectiles own their motion, contact eligibility and detonation. The
//! handler determines the layout. The subtype and guidance mode can change
//! while an actor keeps that handler, including during a nested effect.
use super::{Actor, MOTION, Records, SPEED, Vec3, vector};
use crate::actors::fields::{HEALTH, POSITION, TEAM};
use crate::actors::handler;
use crate::actors::pilots::OWNER as PROXY_OWNER;
use crate::contacts::store_vector;
use crate::geometry::{coarse_step as step, normalize};
use core::array::from_fn;

mod collision;
mod field;
mod guided;
pub use collision::{Explosions, accepts, contact, detonate, packet_allowed};

const POWER: u32 = 26;
const SHELL_TARGET_ID: u32 = 184;
const SHELL_TARGET: u32 = 188;
const SHELL_SOURCE: u32 = 192;
const SHELL_SOURCE_ID: u32 = 196;
const SOURCE: u32 = 200;
const SOURCE_ID: u32 = 204;
const SUBTYPE: u32 = 220;
const MODE: u32 = 224;
const OPTIONS: u32 = 228;
const RANGE: u32 = 166;
const FIELD_SHOT: u8 = 21;
const PROXY: u8 = 18;
const REACQUIRE: u32 = 4;
const SHELL_BYTES: u32 = 212;

pub fn size(handler: u32) -> u32 {
    match handler {
        handler::SHOT => 252,
        handler::MINE | handler::SPLIT => SHELL_BYTES,
        _ => unreachable!("unexpected projectile handler"),
    }
}

fn half(r: Records<'_>, key: u32) -> i32 {
    i32::from(r.u16(key) as i16)
}

fn spawn(r: Records<'_>, actor: Actor) -> Vec3 {
    from_fn(|i| half(r, actor.key() + 160 + 2 * i as u32) << 8)
}

fn linked(r: Records<'_>, actor: Actor, key: u32, saved: u32) -> Option<Actor> {
    let candidate = Actor::at(r.u32(actor.key() + key))?;
    (candidate.id(r) == r.u32(actor.key() + saved)).then_some(candidate)
}

fn refresh_owner(r: Records<'_>, actor: Actor, key: u32, saved: u32) -> Option<Actor> {
    let owner = linked(r, actor, key, saved);
    if owner.is_none() {
        r.set_u32(actor.key() + key, 0);
    }
    owner
}

pub(super) fn facing(r: Records<'_>, actor: Actor, forward: Vec3, lateral: Vec3) {
    actor
        .shape()
        .set_basis(r, crate::geometry::facing(r, forward, lateral));
}

pub trait Motion {
    fn draw(&self) -> u32;
    fn floor(&self, r: Records<'_>, point: Vec3) -> i32;
    fn blocked(&self, r: Records<'_>, from: Vec3, to: Vec3, floors: bool) -> bool;
    fn trace(&self, r: Records<'_>, from: Vec3, to: Vec3) -> Option<(u32, Vec3)>;
    fn field_height(&self, r: Records<'_>, position: u32) -> i32;
    fn wreckage(&self, value: i32);
    fn effect(&self, actor: Actor, code: u8);
    fn trigger(&self, r: Records<'_>, mine: Actor);
    fn allocate(&self, r: Records<'_>, bytes: u32) -> Option<Actor>;
    fn retire(&self, r: Records<'_>, actor: Actor);
}

pub use guided::{Guidance, redirect};

pub fn tick(r: Records<'_>, world: &impl Guidance, handler: u32, actor: Actor, elapsed: u32) {
    match handler {
        handler::SHOT => guided::advance(r, world, actor, elapsed as i32),
        handler::SPLIT => field::shell(r, world, actor, elapsed as i32),
        handler::MINE => field::mine(r, world, actor, elapsed as i32),
        _ => unreachable!("unexpected projectile handler"),
    }
    // Even a stationary, just-retired or expired actor publishes its center.
    actor.shape().refresh_center(r);
}

#[cfg(test)]
mod tests;
