//! Turrets and mounted parts both face targets by their cached centers.
//! Their pose clocks and weapon decisions run in different orders.
use super::{Actor, Records};
use crate::geometry::{Vec3, distance2, heading};
use crate::weapons::cadence;

pub const CLOCK: u32 = 200;
pub const FRAME: u32 = CLOCK + 12;
pub const WEAPON: u32 = 160;
pub const TARGET: u32 = WEAPON + cadence::TARGET;
pub const TARGET_ID: u32 = WEAPON + cadence::TARGET_ID;

/// Patrols and deployable guns use the same weapon and playback fields.
/// Their callers decide when to probe a shot and when to commit it.
pub trait Armed {
    fn draw(&self) -> u32;
    fn select(&self, clip: u32, request: bool);
    fn step(&self, elapsed: u32) -> u32;
    fn bounds(&self, frame: i16);
    fn cadence(&self, elapsed: u32, commit: bool) -> bool;
    fn fire(&self);
    fn impact(&self, selector: u8, mask: u8);
}

pub trait Events: cadence::Events {
    fn step(&self, r: Records<'_>, part: Actor, elapsed: u32) -> u32;
    fn bounds(&self, r: Records<'_>, part: Actor, frame: i16);
    fn stage(&self, r: Records<'_>, part: Actor);
}

pub(super) fn signed(r: Records<'_>, field: u32) -> i32 {
    i32::from(r.u16(field) as i16)
}

/// The exact half turn goes in the positive direction.
pub(super) fn distance(target: i32, current: i32) -> i32 {
    let d = (target - current) & 4095;
    if d > 2048 { d - 4096 } else { d }
}

/// Only a clamped heading is normalized.
pub(super) fn limit(target: i32, home: i32) -> i32 {
    match distance(target, home) {
        d if d > 768 => (home + 768) & 4095,
        d if d < -768 => (home - 768) & 4095,
        _ => target,
    }
}

pub(super) fn advance(current: i32, target: i32, movement: i32) -> i32 {
    let d = distance(target, current);
    let step = movement.min(d.abs());
    current.wrapping_add(if d < 0 { step.wrapping_neg() } else { step }) & 4095
}

pub(super) fn elevation(angle: i32) -> i32 {
    (angle.wrapping_neg() >> 12).clamp(-512, 512)
}

pub(super) fn offset(r: Records<'_>, part: Actor, target: Actor) -> Vec3 {
    let from = part.shape().center(r);
    let to = target.shape().center(r);
    core::array::from_fn(|i| to[i].wrapping_sub(from[i]))
}

pub(super) fn angles(r: Records<'_>, [x, y, z]: Vec3, vertical: bool) -> (i32, i32) {
    let yaw = (heading(r, z, x) >> 12) & 4095;
    let pitch = if vertical {
        elevation(heading(r, distance2(x, z), y))
    } else {
        0
    };
    (yaw, pitch)
}
