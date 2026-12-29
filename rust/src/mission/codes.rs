//! Player-entered mission shortcuts. A recognized command is accepted
//! even when the current player count suppresses its effect.
#![forbid(unsafe_code)]
mod action;
use crate::actors::SESSION_MODE as MODE;
use crate::actors::fields::{HEALTH, MAX_HEALTH as LIMIT, U_SHIFT};
use crate::actors::pilots::JUMP_FLAGS;
use crate::mission::phase::{ASSAULT, RESULT_A, RESULT_B};
use crate::{
    actors::{Actor, SESSION, pilots},
    records::Records,
    weapons::ammo::{self, Slot},
};
pub(crate) use action::recognized;
use action::{Action, decode};

use crate::actors::PLAYER_COUNT;
pub(crate) const OVERRIDE: u32 = 0x511f60;
use crate::mission::phase::{COUNTDOWN, PHASE, RESULT};

const POINTS: u32 = 100;
const METERS: u32 = 84;

pub trait Health {
    fn initialize(&self, r: Records<'_>, meter: u32, limit: i32);
    fn injury(&self, r: Records<'_>, actor: Actor, previous: i32);
}

fn finish(r: Records<'_>, slot: u32) {
    let session = r.u32(SESSION);
    if r.u32(session + MODE) == ASSAULT {
        r.set_u32(COUNTDOWN, 120);
        let score = r.u32(session + RESULT_B).wrapping_sub(slot).wrapping_add(1);
        r.set_u32(session + RESULT_A, score);
    } else {
        r.set_u32(PHASE, RESULT);
        r.set_u32(session + RESULT_A, r.u32(session + RESULT_B));
    }
}

fn restore(r: Records<'_>, host: &impl Health, actor: Actor, raise: bool) {
    let a = actor.key();
    if raise {
        r.set_u16(a + LIMIT, i16::MAX as u16);
    }
    let limit = r.u16(a + LIMIT);
    let previous = actor.health(r);
    r.set_u16(a + HEALTH, limit);
    let meter = r.u32(a + pilots::BLOCK) + METERS;
    host.initialize(r, meter, limit as i16 as i32);
    if actor.effect_group(r).is_some() {
        host.injury(r, actor, previous.into());
    }
}

impl Action {
    fn apply(self, r: Records<'_>, host: &impl Health, player: u32) {
        use Action::*;
        let actor = Actor::at(r.player_key(player));
        match (self, actor) {
            (Boost(index), Some(actor)) => ammo::boost(r, Slot::of(r, actor, index)),
            (Refill(index), Some(actor)) => {
                ammo::refill(r, Slot::of(r, actor, index), -1);
            }
            (Points, Some(actor)) => {
                let side = actor.player_slot(r) as i8 as i32;
                let key = (r.u32(SESSION) + POINTS).wrapping_add_signed(4 * side);
                r.set_u32(key, r.u32(key).wrapping_add(200));
            }
            (ChangeTexture, _) => {
                if r.u32(PLAYER_COUNT) == 1
                    && let Some(first) = Actor::at(r.player_key(0))
                {
                    let key = first.key() + U_SHIFT;
                    r.set_u8(key, 128u8.wrapping_sub(r.u8(key)));
                }
            }
            (Finish, _) => finish(r, player),
            (Override, _) => r.set_u8(OVERRIDE + player, 1),
            (Jump, Some(actor)) => {
                let key = r.u32(actor.key() + pilots::BLOCK) + JUMP_FLAGS;
                r.set_u8(key, r.u8(key) | 1);
            }
            (Restore | RaiseLimit, Some(actor)) => restore(r, host, actor, self == RaiseLimit),
            (_, None) => {}
        }
    }
}

pub fn apply(r: Records<'_>, host: &impl Health, digits: u32, player: u32) -> bool {
    let Some(action) = decode(digits) else {
        return false;
    };
    action.apply(r, host, player);
    true
}

#[cfg(test)]
mod tests;
