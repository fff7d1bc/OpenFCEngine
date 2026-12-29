//! Class 21 guns move with a carrier or squad. Targeting uses the old
//! centers. The new socket, pose and frame take effect in that order.
use super::{Actor, Records, aiming::*};
use crate::actors::fields::SPEED;
use crate::contacts::{store_vector, vector};
use crate::geometry::{product, rotate, sincos, world_axes};
use crate::weapons::cadence;

const SELECTOR: u32 = 166;
const YAW: u32 = 220;
const PITCH: u32 = 222;
const RATE: u32 = 224;
const HOME: u32 = 228;
const SOCKET: u32 = 230;
const LATCH: u32 = 231;
const FLAGS: u32 = 232;
const PARENT: u32 = 236;
const BASE_SPEED: u32 = 268;
const OWNER_FLAGS: u32 = 280;
const OWNER_YAW: u32 = 298;
const WORLD: u32 = 0x1000;

const BY_SPEED: u16 = 2;
const DISABLED: u16 = 4;
const OWNER_WEAPON: u16 = 8;
const TRACK_PITCH: u16 = 16;
const FIXED: u16 = 32;
const STAGED: u16 = 128;
const LIMITED: u16 = 0x4000;
const HOLD: u16 = 0x8000;
const IDLE: u8 = 0;
const PENDING: u8 = 1;
const READY: u8 = 2;

fn turn(r: Records<'_>, part: u32, axis: u32, target: i32, elapsed: u32) {
    let current = signed(r, part + axis);
    if current == target {
        return;
    }
    let movement = r.u32(part + RATE).wrapping_mul(elapsed);
    r.set_u16(
        part + axis,
        advance(current, target, movement as i32) as u16,
    );
}

// At the upper cutoff an odd limit can overshoot level pitch.
fn speed_pitch(limit: i32, speed: i32) -> i32 {
    let quarter = limit >> 2;
    let span = limit >> 1;
    if speed > limit - quarter {
        0
    } else if speed < quarter || span == 0 {
        1024
    } else {
        1024 + ((quarter - speed) << 10) / span
    }
}

fn tilt(up: i32, forward: i32, sine: i32, cosine: i32) -> (i32, i32) {
    (
        product(up, cosine).wrapping_sub(product(forward, sine)),
        product(forward, cosine).wrapping_add(product(up, sine)),
    )
}

fn follow_speed(r: Records<'_>, part: Actor, owner: Actor, elapsed: u32) {
    let pitch = speed_pitch(
        signed(r, owner.key() + BASE_SPEED),
        r.u32(owner.key() + SPEED) as i32,
    );
    turn(r, part.key(), PITCH, pitch, elapsed);
    let pitch = r.u16(part.key() + PITCH);
    let mut basis = owner.shape().pose(r).basis;
    if pitch != 0 {
        let (sine, cosine) = sincos(r, pitch);
        for i in 0..3 {
            (basis[1][i], basis[2][i]) = tilt(basis[1][i], basis[2][i], sine, cosine);
        }
    }
    part.shape().set_basis(r, basis);
}

fn aim(r: Records<'_>, part: Actor, parent: Actor, elapsed: u32, flags: u16, world: bool) {
    let a = part.key();
    let home = signed(r, a + HOME);
    let current = signed(r, a + YAW);
    let mut yaw = home;
    let mut pitch = 0;
    if r.u8(a + SELECTOR) == 0 || home < 0 {
        yaw = (current + 2048) & 4095;
    } else if flags & HOLD != 0 {
        yaw = current;
    } else if let Some(target) =
        Actor::at(r.u32(a + TARGET)).filter(|other| other.id(r) == r.u32(a + ID))
    {
        (yaw, pitch) = angles(r, offset(r, part, target), flags & TRACK_PITCH != 0);
        if !world {
            yaw = (yaw - i32::from(r.u16(parent.key() + OWNER_YAW))) & 4095;
        }
    }
    turn(r, a, PITCH, pitch, elapsed);
    if current != yaw && flags & LIMITED != 0 {
        yaw = limit(yaw, home);
    }
    turn(r, a, YAW, yaw, elapsed);
}

fn pose(r: Records<'_>, part: Actor, owner: Actor, elapsed: u32) {
    let a = part.key();
    let flags = r.u16(a + FLAGS);
    if flags & BY_SPEED != 0 {
        return follow_speed(r, part, owner, elapsed);
    }
    let world = r.u32(owner.key() + OWNER_FLAGS) & WORLD != 0;
    if flags & FIXED != 0 {
        r.set_u16(a + YAW, r.u16(a + HOME));
    } else {
        aim(r, part, owner, elapsed, flags, world);
    }
    let mut axes = world_axes(r, signed(r, a + YAW), signed(r, a + PITCH), 0);
    if !world {
        let parent = owner.shape().pose(r).basis;
        axes = axes.map(|axis| rotate(&parent, axis));
    }
    part.shape().set_basis(r, axes);
}

fn events(r: Records<'_>, a: u32, packet: u32) {
    let mut payload = packet >> 1;
    while payload != 0 {
        let event = payload & 63;
        match event {
            2 => r.set_u16(a + FLAGS, r.u16(a + FLAGS) | HOLD),
            3 => r.set_u16(a + FLAGS, r.u16(a + FLAGS) & !HOLD),
            _ => {}
        }
        if matches!(event, 1 | 2) && r.u8(a + LATCH) == PENDING {
            r.set_u8(a + LATCH, READY);
        }
        payload >>= 6;
    }
}

fn fire(r: Records<'_>, host: &impl Events, part: Actor, owner: Actor, elapsed: u16) {
    let a = part.key();
    let flags = r.u16(a + FLAGS);
    if flags & DISABLED != 0 {
        return;
    }
    let weapon = a + WEAPON;
    if flags & OWNER_WEAPON != 0 {
        cadence::update(r, host, weapon, elapsed, owner, 0, 1);
        return;
    }
    match r.u8(a + LATCH) {
        READY => {
            r.set_u8(a + LATCH, IDLE);
            host.fire(r, weapon, part, owner.key(), 1);
        }
        IDLE if flags & HOLD == 0 => {
            let commit = u8::from(flags & STAGED == 0);
            let accepted = cadence::update(r, host, weapon, elapsed, part, owner.key(), commit);
            // The search or fire callback can change the staging policy.
            if accepted != 0 && r.u16(a + FLAGS) & STAGED != 0 {
                r.set_u8(a + LATCH, PENDING);
                host.stage(r, part);
            }
        }
        _ => {}
    }
}

pub fn update(r: Records<'_>, part: Actor, elapsed: u32, host: &impl Events) {
    let a = part.key();
    let Some(owner) = Actor::at(r.u32(a + PARENT)).filter(|actor| actor.id(r) as i32 > 0) else {
        return;
    };
    let origin = owner.shape().socket(r, r.u8(a + SOCKET).into());
    part.shape().set_origin(r, origin);
    pose(r, part, owner, elapsed);
    part.shape().refresh_center(r);
    store_vector(r, a + 120, vector(r, a + 68));
    // Bounds follow the stepped frame, but its center is used next tick.
    if r.u32(r.u32(part.shape().key()) + 16) != 0 {
        events(r, a, host.step(r, part, elapsed));
        host.bounds(r, part, r.u16(a + FRAME) as i16);
    }
    fire(r, host, part, owner, elapsed as u16);
}

#[cfg(test)]
mod tests;
