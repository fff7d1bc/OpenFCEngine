//! Firing is synchronous. The request keeps the original aim and selected
//! supply. A sound, effect or child actor can change the live records before
//! the trigger settles its cost.
#![forbid(unsafe_code)]
use crate::actors::fields::{MODEL, SPEED};
use crate::actors::pilots::{
    BLOCK as PLAYER_DATA, EXCLUDE, INDEX as PLAYER_INDEX, PROXY, TARGET, TARGET_ID,
};
use crate::actors::{self, Actor};
use crate::contacts::vector;
use crate::geometry::Vec3;
use crate::records::Records;
pub mod actor;
pub mod ammo;
pub mod area;
pub mod beam;
pub mod cadence;
pub mod config;
pub mod impact;
pub mod launch;
pub mod player;
pub mod projectile;
#[cfg(test)]
mod tests;

const PENDING: u32 = 152;
const GENERATION: u32 = 156;
const WEAPON_LATCH: u32 = 165;
const ACTIVE_RESERVE: i32 = 10;
use crate::mission::codes::OVERRIDE;

const AMOUNT: u32 = 12;
const RATE: u32 = 18;
const REACH: u32 = 22;
const SOURCE_EFFECT: u32 = 27;
const SOUND: u32 = 28;
const MOTION: u32 = 120;
const FACING: u32 = 160;
const MINE: u8 = 15;

fn separation(a: Vec3, b: Vec3) -> i32 {
    let [x, y, z]: Vec3 = core::array::from_fn(|i| a[i].wrapping_sub(b[i]).wrapping_abs());
    let major = x.max(y);
    let rest = major.min(z).wrapping_add(x.min(y));
    major.max(z).wrapping_add(rest >> 2)
}

fn room(r: Records<'_>) -> bool {
    r.active().limit().wrapping_sub(r.active().count()) >= ACTIVE_RESERVE
}

fn world(value: u16) -> i32 {
    i32::from(value as i16) << 4
}

fn follows_target(kind: u8) -> bool {
    matches!(kind, 3 | 18 | 19 | 21)
}

#[derive(Clone, Copy)]
pub struct Prediction {
    pub origin: Vec3,
    pub point: Vec3,
    pub direction: Vec3,
    pub speed: i32,
    pub reach: i32,
    pub motion: i32,
}

/// The firing point can move when a lobbed shell clears its own model.
pub struct Launch {
    pub source: u32,
    pub origin: Vec3,
    pub amount: u32,
    pub descriptor: u32,
    pub flags: u32,
}

pub enum Payload {
    Moving {
        direction: Vec3,
        target: u32,
        kind: u8,
        options: u32,
        selector: u8,
        operand: u16,
        effect: u8,
    },
    Mine {
        velocity: Option<Vec3>,
        absolute: bool,
    },
    Split {
        target: u32,
        point: Option<Vec3>,
        kind: u8,
        effect: u8,
    },
    Burst,
}

/// Commands shared by player weapons and actor weapons. Points cross
/// the boundary by value, even when a nested call replaces the target.
pub trait Shots {
    fn socket(&self, r: Records<'_>, model: u32, socket: u32) -> Vec3;
    fn effect(&self, owner: u32, id: u8, placement: Option<&[u32; 19]>, player: bool) -> u32;
    fn area(&self, r: Records<'_>, actor: Actor, amount: u32, variant: Option<u32>) -> bool;
    fn chain(&self, r: Records<'_>, shot: area::ribbon::Shot);
    fn normalize(&self, r: Records<'_>, point: Vec3) -> Vec3;
    fn lead(&self, r: Records<'_>, prediction: Prediction) -> Vec3;
    fn arc(&self, r: Records<'_>, speed: i32, origin: Vec3, target: Vec3, gravity: i32) -> Vec3;
    fn launch(&self, r: Records<'_>, launch: &mut Launch, payload: Payload) -> u32;
}

fn placement(point: Vec3, mode: u8) -> [u32; 19] {
    let mut out = [0; 19];
    out[4..7].copy_from_slice(&point.map(|v| v as u32));
    out[18] = u32::from(mode) << 8;
    out
}
