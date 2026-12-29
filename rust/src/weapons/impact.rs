//! Impact effect selection. A request can replace the effect table, change
//! the actor class or cause another impact before the next channel runs.
#![forbid(unsafe_code)]
use crate::{actors::Actor, records::Records};

pub(super) const PLAYER: u8 = 1;
pub(super) const SHOT: u8 = 2;
pub(super) const SPLIT: u8 = 7;
use super::MINE;
pub(super) const PROXY: u8 = 18;
const COMPOUND_PART: u8 = 21;

use crate::effects::AGGREGATES as TABLES;
const EXPLICIT_ID: u32 = 0x40000;
const VARIANT: u32 = 2;

/// The split's saved center overlaps the source field on a shot or mine.
/// Follow exactly one class-specific link. Only a proxy counts on that link.
pub fn player_bank(r: Records<'_>, actor: Actor) -> bool {
    let owner = match actor.class(r) {
        PLAYER | PROXY => return true,
        SPLIT => 192,
        SHOT | MINE => 200,
        _ => return false,
    };
    Actor::at(r.u32(actor.key() + owner)).is_some_and(|source| source.class(r) == PROXY)
}

pub fn aggregate(r: Records<'_>, selector: u8) -> u32 {
    r.u32(TABLES + 4 * u32::from(selector))
}

/// The first two aggregate bytes select setup and patrol death effects.
pub fn automatic(r: Records<'_>, actor: Actor, offset: u32) -> Option<u8> {
    let bands = actor.bands(r);
    if bands == 0 || actor.flags(r) & EXPLICIT_ID != 0 {
        return None;
    }
    let row = aggregate(r, bands);
    (row != 0)
        .then(|| r.u8(row + offset))
        .filter(|&code| code != 0)
}

pub fn secondary(r: Records<'_>, actor: Actor) -> Option<u8> {
    automatic(r, actor, 1)
}

/// Only flash generators receive the amount. Creation may update either
/// the effect's definition or the selected weapon before the copy.
pub fn flash(r: Records<'_>, host: &impl super::Shots, actor: Actor, amount: u32) {
    let player = player_bank(r, actor);
    let code = r.u8(amount + (super::SOURCE_EFFECT - super::AMOUNT));
    let effect = host.effect(actor.key(), code, None, player);
    if effect != 0 {
        let item = r.u32(effect + 32);
        if r.u8(item + 4) == 92 {
            r.set_u16(item + 46, r.u16(amount));
        }
    }
}

pub struct Effect {
    pub id: u8,
    pub player: bool,
    pub wreckage: bool,
}

pub fn emit(
    r: Records<'_>,
    actor: Actor,
    selector: u8,
    mask: u16,
    mode: u32,
    mut draw: impl FnMut() -> u32,
    mut request: impl FnMut(Effect),
) {
    let mut send = |id| {
        request(Effect {
            id,
            player: player_bank(r, actor),
            wreckage: actor.class(r) == COMPOUND_PART,
        });
    };
    if actor.flags(r) & EXPLICIT_ID != 0 {
        // Explicit actor effects can request zero.
        send(actor.bands(r));
        return;
    }
    let table = || aggregate(r, selector);
    let initial = table();
    if initial == 0 {
        return;
    }
    const ALTERNATE: u32 = 26;
    if mode == 0 {
        let id = r.u8(initial + ALTERNATE);
        if id != 0 {
            send(id);
        }
        return;
    }

    let mut choose = |channel: u32| {
        let policy = r.u8(table() + 24);
        let alternate = policy & 1 == 0 && channel == 0 && mode == VARIANT && draw() & 1 != 0;
        let offset = if alternate {
            ALTERNATE
        } else {
            4 + 4 * channel
        };
        r.u8(table() + offset)
    };
    // A nonzero ID counts even if the request cannot allocate an effect.
    let mut found = false;
    for channel in 0..5 {
        if mask & (1 << channel) != 0 {
            let id = choose(channel);
            if id != 0 {
                send(id);
                found = true;
            }
        }
    }
    if !found {
        // A fresh choice can draw again even if channel zero already ran.
        let id = choose(0);
        if id != 0 {
            send(id);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn only_a_split_follows_the_earlier_link() {
        // The shot's source word would be out of bounds on this split.
        fixture(0x10000, 200, |r| {
            let actor = Actor::at(0x10000).unwrap();
            r.set_u8(actor.key() + 22, SPLIT);
            r.set_u32(actor.key() + 192, 0x10040);
            for class in 0..=u8::MAX {
                r.set_u8(0x10040 + 22, class);
                assert_eq!(player_bank(r, actor), class == PROXY);
            }
            r.set_u32(actor.key() + 192, 0);
            assert!(!player_bank(r, actor));
        });
    }

    #[test]
    fn immediate_request_can_switch_effect_bank_and_wreckage_owner() {
        fixture(0x4a0000, 65536, |r| {
            let actor = Actor::at(0x4a0100).unwrap();
            let table = 0x4a0200;
            r.set_u32(TABLES, table);
            r.set_u8(actor.key() + 22, COMPOUND_PART);
            r.set_u8(table + 8, 41);
            r.set_u8(table + 12, 42);
            let mut effects = Vec::new();
            emit(
                r,
                actor,
                0,
                6,
                VARIANT,
                || panic!("only the first channel draws"),
                |effect| {
                    effects.push((effect.id, effect.player, effect.wreckage));
                    r.set_u8(actor.key() + 22, PLAYER);
                },
            );
            assert_eq!(effects, [(41, false, true), (42, true, false)]);
        });
    }

    #[test]
    fn draw_can_replace_the_definition_or_retry_on_a_missing_id() {
        fixture(0x4a0000, 65536, |r| {
            let actor = Actor::at(0x4a0100).unwrap();
            let first = 0x4a0200;
            let second = 0x4a0300;
            r.set_u32(TABLES, first);
            r.set_u8(first + 26, 7);
            r.set_u8(second + 26, 9);
            let mut ids = Vec::new();
            let mut draws = 0;
            emit(
                r,
                actor,
                0,
                1,
                VARIANT,
                || {
                    draws += 1;
                    if draws == 2 {
                        r.set_u32(TABLES, second);
                    }
                    draws - 1
                },
                |effect| ids.push(effect.id),
            );
            assert_eq!(draws, 2);
            assert_eq!(ids, [9]);
        });
    }
}
