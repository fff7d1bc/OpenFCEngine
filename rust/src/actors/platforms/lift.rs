//! A lift has two clocks. Contacts postpone the next step by a number
//! of visits. Stop dwell time counts down in elapsed mission ticks.
use super::*;
use crate::actors::pilots;

const STOPS: u32 = 160;
const DWELLS: u32 = 172;
const UP: u32 = 184;
const DOWN: u32 = 188;
const COUNTDOWN: u32 = 192;
const WAIT: u32 = 196;
const FLAGS: u32 = 198;
const MATERIAL: u32 = 199;
const COUNT: u32 = 200;
const CURRENT: u32 = 201;
const TARGET: u32 = 202;
const DIRECTION: u32 = 203;
const LOOP: u32 = 204;
const STOP: u32 = 205;
const RISING: u8 = 1;
const DESCENDING: u8 = 2;
const USE_BUTTON: u8 = 1;
const DISABLED: u8 = 2;
const SCRIPT_ONLY: u8 = 4;
const SELECT: u8 = 82;
const ENABLE: u8 = 83;

// Authoring numbers the stops from one. The live record instead stores
// signed zero-based byte indices into the two three-word arrays.
fn stop(r: Records<'_>, key: u32, index: i8) -> u32 {
    r.u32((key + STOPS).wrapping_add_signed(4 * i32::from(index)))
}

fn dwell(r: Records<'_>, key: u32, index: i8, flags: u8) -> u32 {
    if flags & (USE_BUTTON | SCRIPT_ONLY) != 0 {
        1
    } else {
        r.u32((key + DWELLS).wrapping_add_signed(4 * i32::from(index)))
    }
}

pub(super) fn initialize(r: Records<'_>, host: &impl Services, actor: Actor, definition: u32) {
    let key = actor.key();
    r.set_u8(key + COUNT, r.u8(definition + 36));
    // All three slots are populated, even on a two-stop lift.
    for i in 0..3 {
        r.set_u32(
            key + STOPS + 4 * i,
            (half(r, definition + 38 + 2 * i) << 4) as u32,
        );
    }
    for i in 0..3 {
        let delay = half(r, definition + 44 + 2 * i) * 256 / 218;
        r.set_u32(key + DWELLS + 4 * i, delay as u32);
    }
    r.set_u32(key + UP, (half(r, definition + 50) * 16 / 300) as u32);
    r.set_u32(key + DOWN, (half(r, definition + 52) * 16 / 300) as u32);
    let flags = r.u8(definition + 56);
    let material = r.u8(definition + 57);
    r.set_u8(key + FLAGS, flags);
    r.set_u8(key + MATERIAL, material);
    r.set_u8(key + STOP, r.u8(definition + 58));
    let first = r.u8(definition + 37);
    let current = first.wrapping_sub(1);
    r.set_u8(key + CURRENT, current);
    r.set_u8(key + LOOP, r.u8(key + CHANNEL));
    r.set_u8(key + CHANNEL, 0);
    if first as i8 >= r.u8(key + COUNT) as i8 {
        r.set_u8(key + DIRECTION, DESCENDING);
        r.set_u8(key + TARGET, current.wrapping_sub(1));
    } else {
        r.set_u8(key + DIRECTION, RISING);
        r.set_u8(key + TARGET, first);
    }
    r.set_u32(key + COUNTDOWN, dwell(r, key, current as i8, flags));
    r.set_u16(key + WAIT, 0);

    // Registration precedes the floor sample. The provider can change
    // both the stop count and the current stop before it returns.
    terrain::register_support(r, actor, material);
    actor
        .shape()
        .set_basis(r, world_axes(r, half(r, definition + 54), 0, 0));
    let floor = host.height(r, vector(r, key + X));
    for i in 0..r.u8(key + COUNT) as i8 {
        let at = key + STOPS + 4 * i as u32;
        r.set_u32(at, r.u32(at).wrapping_add_signed(floor));
    }
    r.set_u32(key + Y, stop(r, key, r.u8(key + CURRENT) as i8));
    actor.shape().refresh_center(r);
}

pub(super) fn contact(r: Records<'_>, actor: Actor) {
    let at = actor.key() + WAIT;
    let wait = r.u16(at) as i16;
    if wait < 20 {
        r.set_u16(at, (wait + 1) as u16);
    }
}

fn select(r: Records<'_>, actor: Actor, value: u8) {
    let key = actor.key();
    if value > 10 {
        // Direct placement updates the center even on a disabled lift.
        let target = value - 11;
        r.set_u32(key + COUNTDOWN, u32::MAX);
        r.set_u8(key + TARGET, target);
        r.set_u32(key + Y, r.u32(key + STOPS + 4 * u32::from(target)));
        actor.shape().refresh_center(r);
        return;
    }
    if value != 0 {
        let target = value - 1;
        let current = i32::from(r.u8(key + CURRENT) as i8);
        if r.u32(key + COUNTDOWN) as i32 <= 0 || current == i32::from(target) {
            return;
        }
        r.set_u8(key + TARGET, target);
        r.set_u8(
            key + DIRECTION,
            if current > i32::from(target) {
                DESCENDING
            } else {
                RISING
            },
        );
    }
    r.set_u32(key + COUNTDOWN, u32::MAX);
}

fn passenger(r: Records<'_>, actor: Actor) -> bool {
    (0..2).any(|slot| {
        Actor::at(r.player_key(slot)).is_some_and(|pilot| {
            r.u32(pilot.key() + pilots::SUPPORT) == actor.key() && pilots::use_pressed(r, pilot)
        })
    })
}

fn ready(r: Records<'_>, actor: Actor, flags: u8, elapsed: u32) -> bool {
    if flags & DISABLED != 0 {
        return false;
    }
    let key = actor.key();
    let wait = r.u16(key + WAIT) as i16;
    if wait > 0 {
        r.set_u16(key + WAIT, (wait - 1) as u16);
        return false;
    }
    let aboard = passenger(r, actor);
    let countdown = r.u32(key + COUNTDOWN);
    if (countdown as i32) < 0 {
        return true;
    }
    if flags & (USE_BUTTON | SCRIPT_ONLY) != 0 {
        if !aboard || flags & SCRIPT_ONLY != 0 {
            return false;
        }
    } else if countdown != 0 {
        let left = countdown.wrapping_sub(elapsed);
        r.set_u32(key + COUNTDOWN, left);
        if left as i32 > 0 {
            return false;
        }
    } else if !aboard {
        return false;
    }
    r.set_u32(key + COUNTDOWN, u32::MAX);
    true
}

fn arrive(r: Records<'_>, host: &impl Services, actor: Actor, target: i8, flags: u8, sound: u8) {
    let key = actor.key();
    r.set_u32(key + Y, stop(r, key, target));
    r.set_u32(key + COUNTDOWN, dwell(r, key, target, flags));
    r.set_u8(key + CURRENT, target as u8);
    if sound != 0 {
        r.set_u8(key + CHANNEL, 0);
        if actor.flags(r) & CHANNEL_ACTIVE != 0 {
            stop_loop(r, host, actor);
        }
    }
    arrival(r, host, actor, STOP);
}

pub(super) fn tick(r: Records<'_>, host: &impl Services, actor: Actor, elapsed: u32) {
    let key = actor.key();
    messages::consume(r, actor, |message| {
        let value = message.value(r);
        match message.command {
            SELECT => select(r, actor, value),
            ENABLE => {
                let flags = r.u8(key + FLAGS);
                r.set_u8(
                    key + FLAGS,
                    if value == 0 {
                        flags | DISABLED
                    } else {
                        flags & !DISABLED
                    },
                );
            }
            _ => return false,
        }
        true
    });
    let flags = r.u8(key + FLAGS);
    if !ready(r, actor, flags, elapsed) {
        return;
    }
    let sound = r.u8(key + LOOP);
    let rising = r.u8(key + DIRECTION) == RISING;
    let target = r.u8(key + TARGET) as i8;
    r.set_u8(key + CHANNEL, sound);
    let rate = r.u32(key + if rising { UP } else { DOWN });
    let step = rate.wrapping_mul(elapsed);
    let start = r.u32(key + Y);
    let height = if rising {
        start.wrapping_add(step)
    } else {
        start.wrapping_sub(step)
    };
    r.set_u32(key + Y, height);

    // Compare the signed heights directly. Overshoot is discarded on
    // arrival, after choosing the next stop and reversing at either end.
    let goal = stop(r, key, target) as i32;
    let reached = if rising {
        height as i32 >= goal
    } else {
        height as i32 <= goal
    };
    if reached {
        let direction = if rising { 1 } else { -1 };
        let next = target.wrapping_add(direction);
        let reverse = if rising {
            next >= r.u8(key + COUNT) as i8
        } else {
            next < 0
        };
        if reverse {
            r.set_u8(key + DIRECTION, if rising { DESCENDING } else { RISING });
            r.set_u8(key + TARGET, target.wrapping_sub(direction) as u8);
        } else {
            r.set_u8(key + TARGET, next as u8);
        }
        arrive(r, host, actor, target, flags, sound);
    }
    actor.shape().refresh_center(r);
}
