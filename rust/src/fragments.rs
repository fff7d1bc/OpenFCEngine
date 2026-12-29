//! One effect descriptor can propel the complete model, split its
//! articulated parts into a temporary actor or shed individual faces.
//! Children may allocate more faces before the parent resumes.
#![forbid(unsafe_code)]
use crate::{
    actors::Actor,
    contacts::{basis, packed, store_basis, store_vector, vector},
    geometry::{Joint, Pose, Rig, Vec3, guidance, model_vector, normalize, rotate, world_axes},
    pool::Route,
    records::Records,
};
use core::array::from_fn;

pub mod components;
mod draw;
pub(crate) use draw::fragments;
mod faces;
mod launch;
mod motion;
#[cfg(test)]
mod tests;

const FINAL_TIMER: u32 = 12;
const FLAGS: u32 = 15;
const MODE: u32 = 16;
const DURATION: u32 = 22;
const POLICY: u32 = 26;
const ATTACHMENT: u32 = 28;
const DEFINITION: u32 = 32;
const POSE: u32 = 52;
const SUCCESSOR: u32 = 100;
const CHILD: u32 = 101;
const PIECE_FLAGS: u32 = 123;
const MODEL_STATE: u32 = 128; // loose faces reuse this for a material table
const HEAD: u32 = 132;
const REMOVE: u8 = 1;
const DEFER: u8 = 8;
const WHOLE: u8 = 8;
const BREAKUP: u8 = 16;

pub(crate) const FREE: u32 = 0x4a2904;
pub(crate) const COUNT: u32 = 0x50e8d8;
pub(crate) const NEXT: u32 = 72;
const POSITION: u32 = 76; // or attachment key
const ATTACHED: u8 = 128;
const KIND: u32 = 40;
const PITCH: u32 = 44;
const YAW: u32 = 46;
const PITCH_RATE: u32 = 48;
const YAW_RATE: u32 = 50;
const VELOCITY: u32 = 52;
const GRAVITY: u32 = 64;
const LIFETIME: u32 = 68;
const RADIUS: u32 = 70;
use crate::catalogue::models::COMMAND_BYTES;
use crate::contacts::IDENTITY;

#[derive(Clone, Copy)]
pub struct Impulse {
    pub direction: Vec3,
    pub magnitude: u16,
}

pub trait Events {
    fn draw(&self) -> u32;
    fn floor(&self, point: Vec3) -> i32;
    fn allocate(&self, bytes: u32, route: Route) -> u32;
    fn release(&self, key: u32);
    fn crowded(&self) -> bool;
    fn attach(&self) -> u32;
    fn spawn(&self, link: u32, code: u32, motion: Option<Impulse>, bank: u32);
    fn request(&self, code: u8, radius: i32, position: Vec3, bank: u32);
    fn split(&self, start: components::Start);
}

pub struct World<'a, H> {
    pub r: Records<'a>,
    pub host: H,
}

fn signed(r: Records<'_>, field: u32) -> i32 {
    i32::from(r.u16(field) as i16)
}
fn bank(r: Records<'_>, owner: u32) -> u32 {
    u32::from((r.u8(owner + MODE) >> 1) & 1)
}
fn source(r: Records<'_>, link: u32) -> u32 {
    if link == 0 { 0 } else { r.u32(link + 52) }
}
fn finish(r: Records<'_>, owner: u32) {
    r.set_u8(owner + FLAGS, r.u8(owner + FLAGS) | REMOVE);
}
fn shape(command: u32) -> u8 {
    ((command >> 8) & 15) as u8
}
fn position(r: Records<'_>, part: u32) -> u32 {
    if r.u8(part + KIND) & ATTACHED != 0 {
        r.u32(part + POSITION) + 40
    } else {
        part + POSITION
    }
}
fn rate(axis: i32, scale: i32) -> i32 {
    axis.wrapping_mul(scale) >> 8
}
