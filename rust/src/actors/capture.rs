//! The team claiming a point gets credit before any capture script.
//! Releasing the point credits the other side. The two counters before
//! the capture counts on pilot and captain records count losses.
use crate::actors::fields;
use crate::actors::fields::{EVENT_SCRIPT as SCRIPT, TEAM, U_SHIFT as UV};
use crate::flight::STATE;
use crate::geometry::distance2;
use crate::mission::assault::{Account, Counter, Scorecard};
#[cfg(test)]
mod tests;
use super::{Actor, Records, SESSION, by_id, class, pilots};

pub const TEAMS: u32 = 246;
pub const TRIGGER: u32 = 252;
pub const SIDE: u32 = 254;
use crate::actors::CAPTAIN;
use crate::actors::PLAYER_COUNT;
const EVENT: u32 = 224;

fn add_point(r: Records<'_>, account: Account, index: i8) {
    let key = account.at(r.u32(SESSION), index);
    r.set_u32(key, r.u32(key).wrapping_add(1));
}

fn player(r: Records<'_>, slot: u32) -> u32 {
    r.u32(r.player_key(slot) + pilots::BLOCK)
}

/// Re-read the player block and session pointer between awards. The
/// packed records can alias a just-updated counter in session data.
fn award_player(r: Records<'_>, slot: u32) {
    for bank in [Account::Funds, Account::Earned] {
        let control = player(r, slot);
        add_point(r, bank, r.u8(control + pilots::INDEX) as i8);
    }
}

fn award_captain(r: Records<'_>) {
    add_point(r, Account::Funds, 1);
    add_point(r, Account::Earned, 1);
}

const PAIR: u32 = 260;
const MARKERS: u32 = 248;
const STEPS: u32 = 250;
const SCRIPT_ENABLED: u32 = 0x0010_0000;

fn claimant(r: Records<'_>, contact: Actor) -> Option<Actor> {
    let owner = match contact.class(r) {
        class::ANIMATED | class::CAPTAIN => return Some(contact),
        class::PLAYER => contact,
        class::PLAYER_PROXY => Actor::at(pilots::owner(r, contact))?,
        _ => return None,
    };
    // Use all sixteen bits for admission, even though the script and
    // captain checks below each strip a different set of tags.
    for slot in 0..2 {
        if let Some(pilot) = Actor::at(r.player_key(slot))
            && pilot.number(r) == owner.number(r)
            && pilots::use_pressed(r, pilot)
        {
            return Some(owner);
        }
    }
    None
}

fn inside(r: Records<'_>, point: Actor, owner: Actor) -> bool {
    let trigger = i32::from(r.u16(point.key() + TRIGGER) as i16);
    let radius = ((trigger + 1024) << 4).wrapping_add(owner.shape().volume_radius(r));
    let [x, y, z] = point.shape().center(r);
    let [ox, oy, oz] = owner.shape().center(r);
    let flat = distance2(x.wrapping_sub(ox), z.wrapping_sub(oz));
    // Both tests use the sign of a wrapping subtraction. A captain can
    // take the point from above, after passing only the horizontal gate.
    if flat.wrapping_sub(radius) >= 0 {
        return false;
    }
    owner.class(r) == class::CAPTAIN || distance2(y.wrapping_sub(oy), flat).wrapping_sub(radius) < 0
}

fn colors(r: Records<'_>, point: Actor, first: u8, team: u8) {
    let p = point.key();
    let pair = r.u32(p + PAIR);
    let index = u32::from(first != team);
    let side = index as u8 + 1;
    r.set_u8(p + TEAM, team);
    r.set_u8(p + SIDE, side);
    r.set_u8(pair + TEAM, team);
    // Both weapons select the opposing team.
    r.set_u8(p + 166, 4);
    r.set_u8(p + 222, 4);
    let opponent = u16::from(r.u8(p + TEAMS + (index ^ 1)));
    r.set_u16(p + 168, opponent);
    r.set_u16(p + 220, opponent);
    r.set_u8(p + 35, r.u8(p + MARKERS + index));
    for axis in 0..2 {
        let step = r.u8(p + STEPS + axis);
        let shift = r.u8(p + UV + axis).wrapping_add(step.wrapping_mul(side));
        let pair = r.u32(p + PAIR);
        r.set_u8(p + UV + axis, shift);
        r.set_u8(pair + UV + axis, shift);
    }
    point.set_flags(r, point.flags(r) & !1);
}

fn credit(r: Records<'_>, owner: Actor, team: u8) {
    let captain = r.u32(CAPTAIN);
    if r.u32(PLAYER_COUNT) == 1 && captain != 0 && r.u8(captain + TEAM) == team {
        award_captain(r);
        Scorecard::captain(r.u32(r.u32(CAPTAIN) + STATE)).increment(r, Counter::TurretsClaimed);
        r.set_u16(r.u32(r.u32(CAPTAIN) + STATE) + 24, 0);
        if owner.number(r) & 0x3fff == r.u16(r.u32(CAPTAIN) + 20) {
            r.set_u32(r.u32(SESSION) + EVENT, 6);
        }
        return;
    }
    // Both players can receive credit. Recheck the second team after
    // the first award, which can alias another slot's membership.
    for slot in 0..2 {
        let pilot = r.player_key(slot);
        if pilot != 0 && r.u8(pilot + TEAM) == team {
            award_player(r, slot);
            Scorecard::pilot(player(r, slot)).increment(r, Counter::TurretsClaimed);
        }
    }
}

/// Check the touching actor's team first. Its resolved owner supplies
/// the position, new team and credit. Publish everything before invoking
/// the script, which can immediately query the same point again.
pub fn touch(r: Records<'_>, point: Actor, contact: Actor, run: impl FnOnce(u32, u16)) {
    let p = point.key();
    if r.u8(p + SIDE) != 0 {
        return;
    }
    let first = r.u8(p + TEAMS);
    let team = r.u8(contact.key() + TEAM);
    if team != first && team != r.u8(p + TEAMS + 1) {
        return;
    }
    let Some(owner) = claimant(r, contact) else {
        return;
    };
    if !inside(r, point, owner) {
        return;
    }
    let team = r.u8(owner.key() + TEAM);
    colors(r, point, first, team);
    credit(r, owner, team);
    let script = r.u32(p + SCRIPT);
    if script != 0 && r.u8(script) != 0 && point.flags(r) & SCRIPT_ENABLED != 0 {
        run(script, owner.number(r) & 0x7fff);
    }
}

fn release_to_players(r: Records<'_>, team: u8) {
    for slot in 0..2 {
        let actor = r.player_key(slot);
        if actor == 0 || r.u32(actor + pilots::BLOCK) == 0 || r.u8(actor + TEAM) != team {
            continue;
        }
        award_player(r, slot);
        let rival = r.u32(CAPTAIN);
        if rival != 0 {
            Scorecard::captain(r.u32(rival + STATE)).increment(r, Counter::TurretsLost);
            r.set_u32(r.u32(SESSION) + EVENT, 8);
        } else {
            Scorecard::pilot(player(r, slot ^ 1)).increment(r, Counter::TurretsLost);
        }
    }
}

pub fn release(r: Records<'_>, point: Actor) {
    if point.class(r) != class::CAPTURE {
        return;
    }
    let side = r.u8(point.key() + SIDE);
    if side == 0 || point.flags(r) & 0x0400_0000 != 0 {
        return;
    }
    let team = r.u8(point.key() + TEAMS + u32::from(side == 1));
    let captain = r.u32(CAPTAIN);
    if r.u32(PLAYER_COUNT) != 1 || captain == 0 || r.u8(captain + TEAM) != team {
        return release_to_players(r, team);
    }
    award_captain(r);
    Scorecard::pilot(player(r, 0)).increment(r, Counter::TurretsLost);
    r.set_u16(r.u32(r.u32(CAPTAIN) + STATE) + 24, 0);
    // Even an untagged zero requests a lookup in this path.
    let saved = r.u32(point.key() + fields::KILLER) & 0x3fff_ffff;
    if let Some(killer) = by_id(r, saved)
        && killer.number(r) & 0x3fff == r.u16(r.u32(CAPTAIN) + 20)
    {
        r.set_u32(r.u32(SESSION) + EVENT, 7);
    }
}
