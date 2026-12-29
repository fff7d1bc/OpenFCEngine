//! Each player has an independent chase camera. The renderer and sound
//! system share one selected view, so an update restores the previous
//! selection after publishing the player's pose.
#![forbid(unsafe_code)]
use crate::actors::fields::POSITION;
use crate::actors::pilots::MUZZLE;
use crate::actors::pilots::{BLOCK as PLAYER, CAMERA_ID as ID, CHANGING, GRANT, HEADING, SHAKE};
use crate::actors::{Actor, SESSION};
use crate::contacts::{store_vector, vector};
use crate::geometry::Vec3;
use crate::records::Records;
mod math;
mod options;
#[cfg(any(test, not(feature = "module-tests")))]
pub(crate) mod preferences;
mod search;
mod view;
pub use options::{Options, notice, opening, request};
use view::Orbit;
pub use view::View;

pub(crate) const VIEW: u32 = 0x511f48;
pub(crate) const GUIDE: u32 = 0x511c08;
const GUIDE_PRESET: u32 = 286;
const GUIDE_HEADING: u32 = 238;

const ACTIVE: u32 = 166;
const ALTERNATE: u32 = 167;
const RISE: u32 = 168;
const RETRY: u32 = 170;
const HOLD: u32 = 174;
const CHASE: u32 = 176;
const HEIGHT: u32 = 212;
const SPEED: u32 = 216;
const OVERRIDE: u32 = 785;
const MAP_GATE: u32 = 786;

const RISING: u32 = 1;
const FIXED: u32 = 2;
const PROBE: u32 = 4;
const REGION: u32 = 8;
const SIDE_VIEW: i32 = -1024;

pub trait Host {
    fn create(&mut self) -> u32;
    fn options(&mut self, index: u8) -> Options;
    fn remember(&mut self, index: u8, mode: u8);
    fn random(&mut self) -> u32;
    fn ray(&mut self, start: Vec3, end: Vec3, hit: Option<&mut Vec3>) -> u32;
}

fn half(r: Records<'_>, key: u32) -> i32 {
    i32::from(r.u16(key) as i16)
}
fn byte(r: Records<'_>, key: u32) -> i32 {
    i32::from(r.u8(key) as i8)
}
fn preset(index: i32) -> u32 {
    0x48c2a8u32.wrapping_add_signed(index.wrapping_mul(20))
}
fn profile(mode: i32) -> u32 {
    0x48c468u32.wrapping_add_signed(mode.wrapping_mul(8))
}

pub fn latch(r: Records<'_>, buttons: u32, key: u32) {
    let down = buttons & r.u32(key) != 0;
    let previous = r.u32(key + 4);
    let next = match (down, previous) {
        (true, 2) => 0, // pressed
        (true, _) => 3,
        (false, 3) => 1,
        (false, 2) => return,
        (false, _) => 2,
    };
    r.set_u32(key + 4, next);
}

pub fn shake(r: Records<'_>, actor: Actor, impulse: i32) {
    let counter = r.u32(actor.key() + PLAYER) + SHAKE;
    let old = half(r, counter);
    if old <= 255 {
        r.set_u16(counter, (old + (impulse / 4).min(255)) as u16);
    }
}

fn reset(r: Records<'_>, pilot: u32) {
    r.set_u8(pilot + ACTIVE, 1);
    r.set_u8(pilot + ALTERNATE, 1);
    r.set_u16(pilot + RETRY, 0);
}

pub fn prepare(r: Records<'_>) {
    if r.u32(preset(0) + 4) as i32 >= 0 {
        return;
    }
    // The high Crowd Control view keeps its negative sentinel.
    for index in 0..9 {
        let entry = preset(index);
        r.set_u32(entry + 4, math::eye_height(half(r, entry + 2)) as u32);
    }
}

pub fn start(r: Records<'_>, host: &mut impl Host, body: Actor, mode: u32) {
    let pilot = r.u32(body.key() + PLAYER);
    let slot = host.create() as u8;
    r.set_u8(pilot + ID, slot);
    place(r, body, pilot, slot, mode);
}

/// A mission may supply only one pilot despite the two-player selection.
/// Reuse its allocated camera if the temporary opening choice differed.
#[cfg(any(test, not(feature = "module-tests")))]
pub(crate) fn restore_opening(r: Records<'_>, host: &mut impl Host, body: Actor) {
    let pilot = r.u32(body.key() + PLAYER);
    let mode = opening(r, host, pilot, body.player_slot(r));
    place(r, body, pilot, r.u8(pilot + ID), mode.into());
}

fn place(r: Records<'_>, body: Actor, pilot: u32, slot: u8, mode: u32) {
    let view = View::select(r, slot as i8 as u32);
    reset(r, pilot);
    let mode_key = profile(mode as i32);
    let entry = preset(byte(r, r.u32(mode_key) + 1));
    let fixed = mode != 0 && r.u32(mode_key + 4) & FIXED != 0;
    let heading = if fixed {
        SIDE_VIEW
    } else {
        half(r, body.key() + HEADING)
    };
    let orbit = Orbit::preset(r, heading, entry);
    let eye = orbit.position(r, pilot, vector(r, body.key() + POSITION), heading);
    view.orient(r, orbit.yaw, orbit.pitch);
    view.place(r, eye);
    store_vector(r, pilot + CHASE, orbit.offset);
    r.set_u32(pilot + HEIGHT, r.u32(body.key() + POSITION + 4));
    r.set_u32(pilot + SPEED, 0);
    r.set_u8(pilot + MUZZLE, 255);
    r.set_u8(pilot + MAP_GATE, 255);
}

pub fn frame_players(r: Records<'_>) {
    let guide = r.u32(GUIDE);
    let entry = preset(byte(r, guide + GUIDE_PRESET) - 1);
    let heading = half(r, guide + GUIDE_HEADING);
    for slot in 0..2 {
        let Some(body) = Actor::at(r.player_key(slot)) else {
            continue;
        };
        let pilot = r.u32(body.key() + PLAYER);
        let orbit = Orbit::preset(r, heading, entry);
        let eye = orbit.position(r, pilot, vector(r, guide + POSITION), heading);
        let view = View::select(r, byte(r, pilot + ID) as u32);
        view.place(r, eye);
        // Keep the guide's heading even for an off-axis entry.
        view.orient(r, heading, orbit.pitch);
        reset(r, pilot);
    }
}

struct Target {
    pilot: u32,
    heading: i32,
    anchor: Vec3,
    center: Vec3,
}

impl Target {
    fn clocks(&self, r: Records<'_>, flags: u32, elapsed: i32) {
        let rise = self.pilot + RISE;
        let old = r.u16(rise) as i16;
        let value = if flags & (RISING | REGION) != 0 {
            let limit = if flags & RISING != 0 { 256 } else { 300 };
            old.wrapping_add(elapsed as i16).min(limit)
        } else {
            old.wrapping_sub(elapsed as i16).max(0)
        };
        r.set_u16(rise, value as u16);
        let wait = half(r, self.pilot + HOLD);
        if wait > 0 {
            r.set_u16(self.pilot + HOLD, wait.wrapping_sub(elapsed) as u16);
        }
    }

    fn follow(
        &mut self,
        r: Records<'_>,
        host: &mut impl Host,
        mode: i32,
        elapsed: i32,
        steps: i32,
    ) {
        let mode = profile(mode);
        let flags = r.u32(mode + 4);
        let choices = r.u32(mode);
        self.clocks(r, flags, elapsed);
        if flags & FIXED != 0 {
            self.heading = SIDE_VIEW;
        }
        if flags & PROBE != 0 {
            self.retry(r, host, choices, elapsed);
        }
        let active = byte(r, self.pilot + ACTIVE);
        let entry = preset(byte(r, choices.wrapping_add_signed(active)));
        let view = View::current(r);
        let (yaw, pitch) = view.angles(r);
        let desired = math::blend(yaw, self.heading + half(r, entry), steps);
        let yaw = math::turn_yaw(yaw, desired, elapsed);
        let desired = math::blend(pitch, half(r, entry + 2), steps);
        let pitch = math::turn(pitch, desired, (elapsed << 9) >> 8);
        let offset = math::chase(vector(r, self.pilot + CHASE), vector(r, entry + 8), elapsed);
        store_vector(r, self.pilot + CHASE, offset);
        let orbit = Orbit {
            yaw,
            pitch,
            height: math::eye_height(pitch),
            offset,
        };
        let eye = orbit.position(r, self.pilot, self.anchor, self.heading);
        view.orient(r, yaw, pitch);
        let adjusted = view.adjust(r, host, self.pilot, elapsed, eye);
        View::current(r).place(r, adjusted);
    }
}

pub fn update(r: Records<'_>, host: &mut impl Host, body: Actor, elapsed: u32, steps: u32) {
    let (elapsed, steps) = (elapsed as i32, steps as i32);
    let pilot = r.u32(body.key() + PLAYER);
    let mut mode = i32::from(options::mode(r, host, body, pilot));
    let mut target = Target {
        pilot,
        heading: half(r, body.key() + HEADING),
        anchor: vector(r, body.key() + POSITION),
        center: body.shape().center(r),
    };
    let height = r.u32(pilot + HEIGHT) as i32;
    let error = target.anchor[1].wrapping_sub(height);
    let (speed, motion) = math::smooth_height(error, r.u32(pilot + SPEED) as i32, elapsed, steps);
    target.anchor[1] = height.wrapping_add(motion);
    r.set_u32(pilot + SPEED, speed as u32);
    r.set_u32(pilot + HEIGHT, target.anchor[1] as u32);
    target.temporary(r, host);

    // A guide hides the temporary camera without cancelling its choice.
    let mut special = byte(r, pilot + OVERRIDE);
    let guide = r.u32(GUIDE);
    if guide != 0 {
        mode = byte(r, guide + GUIDE_PRESET) - 1;
        target.heading = half(r, guide + GUIDE_HEADING);
        target.anchor = vector(r, guide + POSITION);
        target.center = target.anchor;
        special = 0;
    }
    let previous = r.u32(VIEW);
    let view = View::select(r, byte(r, pilot + ID) as u32);
    if special > 0 {
        let orbit = Orbit::preset(r, target.heading, preset(special));
        let eye = orbit.position(r, pilot, target.center, target.heading);
        view.orient(r, orbit.yaw, orbit.pitch);
        view.place(r, eye);
    } else {
        target.follow(r, host, mode, elapsed, steps);
    }
    r.set_u32(VIEW, previous);
}

#[cfg(test)]
mod tests;
