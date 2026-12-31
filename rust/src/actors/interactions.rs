//! Pickups, pads, teleporters and triggers share the authored eligibility
//! filter. The request is a full comparison word but only its low byte
//! can require a fresh use-button press.
use super::{Actor, class, fields, pilots};
use crate::{
    contacts::vector,
    geometry::{Vec3, world_axes},
    records::Records,
    terrain::layer_rank,
};

pub mod screen;
pub mod teleport;
pub mod trigger;

fn signed(r: Records<'_>, field: u32) -> i32 {
    i32::from(r.u16(field) as i16)
}

fn hit_script(r: Records<'_>, actor: Actor, other: Actor, run: impl FnOnce(u32, u32)) {
    let script = r.u32(actor.key() + fields::HIT_SCRIPT);
    if script != 0 {
        run(script, u32::from(other.number(r) & 0x7fff));
    }
}

fn reveal(r: Records<'_>, actor: Actor) {
    if actor.flags(r) & 0x80000 != 0 {
        let draw = actor.key() + fields::DRAW_FLAGS;
        r.set_u8(draw, r.u8(draw) & !16);
    }
}

pub fn can_use(r: Records<'_>, filter: u8, mut target: u16, other: Actor, request: u32) -> bool {
    let a = other.key();
    let value = match filter {
        1 => u32::from(other.class(r)),
        2 if other.class(r) == class::COMPOUND_PART => return false,
        2 => u32::from(other.number(r)),
        3 => u32::from(r.u8(a + fields::GROUP)),
        4 => u32::from(other.team(r)),
        5 => {
            let team = other.team(r);
            target &= (1u32 << (team & 31)) as u16;
            u32::from(team)
        }
        // A proxy shot bypasses both comparison and player input.
        7 => {
            return other.class(r) == class::SHOT
                && Actor::at(r.u32(a + 200))
                    .is_some_and(|source| source.class(r) == class::PLAYER_PROXY);
        }
        8 => u32::from(match other.class(r) {
            class::PLAYER_PROXY => class::PLAYER,
            kind => kind,
        }),
        _ => request,
    };
    if value != target as i16 as u32 {
        return false;
    }
    if request as u8 == 0 {
        return true;
    }
    ready(r, other, |slot| r.player_key(slot))
}

fn ready(r: Records<'_>, other: Actor, occupant: impl Fn(u32) -> u32) -> bool {
    let player = other.class(r) == class::PLAYER;
    // Only the real player restricts the check to its own slots. A proxy
    // can match class one above but still needs both players to be ready.
    (0..2).all(|slot| {
        if player && occupant(slot) != other.key() {
            return true;
        }
        let current = occupant(slot);
        Actor::at(current).is_none_or(|pilot| pilots::use_pressed(r, pilot))
    })
}

#[cfg(test)]
mod tests;
