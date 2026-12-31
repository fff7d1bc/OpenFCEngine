//! A spawn order reserves its place before construction and keeps it
//! until the release sweep. PA also tracks creation and loss by category.
#![forbid(unsafe_code)]
use super::{Actor, Records, SESSION};
use crate::actors::SESSION_MODE as MODE;
use crate::actors::fields::TEAM as ACTOR_TEAM;
use crate::actors::pilots::BLOCK as PROFILE;
use crate::flight::STATE as CAPTAIN_STATE;
use crate::mission::assault::{Counter, Scorecard, Unit};
use crate::mission::phase::ASSAULT;

pub mod spawns;
pub mod templates;

pub(crate) const TABLE: u32 = 0x4a2fbc;
use crate::actors::CAPTAIN;

const DESCRIPTOR: u32 = 4;
const PERIOD: u32 = 12;
const REMAINING: u32 = 18;
const TIME: u32 = 20;
const LIVE: u32 = 22;
const CONDITION: u32 = 24;
const ACTION: u32 = 28;
const REQUEST: u32 = 32;
const TEMPLATE: u32 = 40;
const TEAM: u32 = 28;
const KIND: u32 = 29;

const COUNTDOWN: u32 = 24;

#[derive(Clone, Copy, PartialEq, Eq)]
enum Credit {
    Created,
    Released,
}

enum Owner {
    Captain,
    Pilot(Actor),
}

fn owner(r: Records<'_>, captain: Option<Actor>, team: u8, credit: Credit) -> Option<Owner> {
    let matches = |a: Actor| r.u8(a.key() + ACTOR_TEAM) == team;
    let pilot = |slot: u32| Actor::at(r.player_key(slot));
    if captain.is_some_and(matches) {
        return Some(Owner::Captain);
    }
    // A request tests both players in order. Release tests only the
    // first available side and infers the other, even for an unknown team.
    let first = pilot(0);
    if credit == Credit::Released && captain.is_some() {
        return first.map(Owner::Pilot);
    }
    if first.is_some_and(matches) {
        return first.map(Owner::Pilot);
    }
    pilot(1)
        .filter(|&p| credit == Credit::Released || matches(p))
        .map(Owner::Pilot)
}

fn increment(r: Records<'_>, field: u32) {
    r.set_u16(field, r.u16(field).wrapping_add(1));
}

fn account(r: Records<'_>, template: u32, credit: Credit) {
    let captain = Actor::at(r.u32(CAPTAIN));
    let Some(owner) = owner(r, captain, r.u8(template + TEAM), credit) else {
        return;
    };
    let pilot = match owner {
        Owner::Captain => 0,
        Owner::Pilot(actor) => r.u32(actor.key() + PROFILE),
    };
    let Some(unit) = Unit::from_template(r.u8(template + KIND)) else {
        return;
    };
    let counter = match credit {
        Credit::Created => Counter::Created(unit),
        Credit::Released => Counter::Released(unit),
    };
    if pilot != 0 {
        Scorecard::pilot(pilot).increment(r, counter);
        // Losing a player unit prompts a fresh strategy decision. The
        // captain's weapon and movement targets remain undisturbed.
        if credit == Credit::Released
            && let Some(live) = Actor::at(r.u32(CAPTAIN))
        {
            let state = r.u32(live.key() + CAPTAIN_STATE);
            r.set_u16(state + COUNTDOWN, 0);
        }
    } else if let Some(cpu) = captain {
        let state = r.u32(cpu.key() + CAPTAIN_STATE);
        Scorecard::captain(state).increment(r, counter);
    }
}

fn assault(r: Records<'_>) -> bool {
    r.u32(r.u32(SESSION) + MODE) == ASSAULT
}

pub fn request(
    r: Records<'_>,
    entry: u32,
    mut run: impl FnMut(u32) -> u32,
    create: impl FnOnce(u32),
) {
    // Bind this descriptor before evaluating the condition. The program
    // may replace the registry entry or rewrite fields on the bound order.
    let order = r.u32(entry + DESCRIPTOR);
    if run(r.u32(order + CONDITION)) == 0 {
        return;
    }
    let remaining = r.u16(order + REMAINING);
    if remaining as i16 > 0 {
        r.set_u16(order + REMAINING, remaining - 1);
    }
    increment(r, order + LIVE);
    if assault(r) {
        account(r, r.u32(order + TEMPLATE), Credit::Created);
    }
    create(order + REQUEST);
    // Construction can change the program. It sees the published actor.
    run(r.u32(order + ACTION));
}

/// Keep the initial length but resolve each slot only when visited.
/// A completion script may replace later entries during the same pass.
fn entries(r: Records<'_>) -> impl Iterator<Item = u32> {
    let table = r.u32(TABLE);
    let count = r.u32(table) as i32;
    (0..count).map(move |i| r.u32(table + 4 + 4 * i as u32))
}

pub fn release(r: Records<'_>, actor: Actor) {
    let number = u32::from(actor.number(r));
    // Duplicates each lose one live unit. Compare the entire template
    // word, including its high bits, with the unsigned actor number.
    for entry in entries(r) {
        let order = r.u32(entry + DESCRIPTOR);
        let template = r.u32(order + TEMPLATE);
        if r.u32(template) != number {
            continue;
        }
        let live = order + LIVE;
        r.set_u16(live, r.u16(live).wrapping_sub(1));
        if assault(r) {
            account(r, template, Credit::Released);
        }
    }
}

#[cfg(test)]
mod tests;
