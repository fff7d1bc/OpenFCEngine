//! Weapons measure distance on the ground plane. Acquiring a fresh lock
//! uses a narrower cone and stricter flags than retaining an existing one.
#![forbid(unsafe_code)]
use crate::actors::fields::{DIRECTION as BODY_FORWARD, TEAM, X, Z};
use crate::actors::pilots::{BLOCK as PLAYER_DATA, EXCLUDE, TARGET, TARGET_ID};
use crate::actors::{
    Actor,
    active::{self, Extent},
};
use crate::geometry::{product, root_q16};
use crate::records::Records;

pub mod search;
#[cfg(test)]
mod tests;

const PLAYER: u8 = 1;
const PLAYER_AIM: u32 = 160;

const COOLDOWN: u32 = 120;
const LOST: u32 = 0x20001;
const INELIGIBLE: u32 = LOST | 4;

#[derive(Clone, Copy)]
pub struct Cone {
    radius: i32,
    cutoff: i32,
}

const PICK: Cone = Cone::new(0x18000, 0xf9ee);
const KEEP: Cone = Cone::new(0x18000, 0xe804);

impl Cone {
    pub const fn new(radius: u32, cutoff: u32) -> Self {
        Self {
            radius: radius as i32,
            cutoff: cutoff as i32,
        }
    }

    fn component(self, r: Records<'_>, source: Actor, target: Actor, axis: u32) -> Option<i32> {
        let d = r
            .u32(target.key() + axis)
            .wrapping_sub(r.u32(source.key() + axis)) as i32;
        // The preliminary square includes the edge. The circle excludes it.
        (d <= self.radius && d >= self.radius.wrapping_neg()).then_some(d)
    }

    pub fn distance(self, r: Records<'_>, source: Actor, target: Actor) -> Option<i32> {
        let dx = self.component(r, source, target, X)?;
        let dz = self.component(r, source, target, Z)?;
        let squared = product(dx, dx).wrapping_add(product(dz, dz));
        let distance = root_q16(squared as u32) as i32;
        if distance >= self.radius {
            return None;
        }
        if self.cutoff <= -65536 || distance <= 8 {
            return Some(distance);
        }

        let aim = source.key()
            + if source.class(r) == PLAYER {
                PLAYER_AIM
            } else {
                BODY_FORWARD
            };
        let dot = product(dx, r.u32(aim) as i32).wrapping_add(product(dz, r.u32(aim + 8) as i32));
        // Quantize the reciprocal of half the distance first. Applying
        // the sign after multiplication rounds negative projections up.
        let scale = (0x8000_0000u32 / ((distance as u32) >> 1)) as i32;
        let magnitude = product(dot.wrapping_abs(), scale);
        let projection = if dot < 0 {
            magnitude.wrapping_neg()
        } else {
            magnitude
        };
        (projection >= self.cutoff).then_some(distance)
    }
}

pub fn nearest(r: Records<'_>, source: Actor, exclude: Option<Actor>, cone: Cone) -> Option<Actor> {
    let mut limit = cone.radius;
    let mut winner = None;
    for target in active::slots(r, Extent::Live) {
        if r.u8(source.key() + TEAM) == r.u8(target.key() + TEAM)
            || target.id(r) as i32 <= 0
            || Some(target) == exclude
            || target == source
            || target.flags(r) & INELIGIBLE != 0
        {
            continue;
        }
        // Every probe uses the original radius. A tie keeps the earlier slot.
        if let Some(distance) = cone.distance(r, source, target)
            && distance < limit
        {
            winner = Some(target);
            limit = distance;
        }
    }
    winner
}

pub fn acquire(r: Records<'_>, actor: Actor, automatic: bool) {
    let player = r.u32(actor.key() + PLAYER_DATA);
    let current = r.u32(player + TARGET);
    // Cycling remembers the current lock even on a miss. An automatic
    // search with no lock first removes any stale exclusion.
    if !automatic || current == 0 {
        r.set_u32(player + EXCLUDE, current);
    }
    let exclude = Actor::at(r.u32(player + EXCLUDE));
    if let Some(found) = nearest(r, actor, exclude, PICK) {
        r.set_u32(player + TARGET, found.key());
        r.set_u32(player + TARGET_ID, found.id(r));
        if automatic {
            r.set_u32(player + EXCLUDE, 0);
        }
    }
}

fn cooldown(before: u32, elapsed: u32) -> Option<u32> {
    if before as i32 <= 0 {
        return None;
    }
    Some((before.wrapping_sub(elapsed) as i32).max(0) as u32)
}

pub fn tick(r: Records<'_>, actor: Actor, elapsed: u32) {
    let player = r.u32(actor.key() + PLAYER_DATA);
    for slot in 0..3 {
        let timer = player + COOLDOWN + 4 * slot;
        if let Some(next) = cooldown(r.u32(timer), elapsed) {
            r.set_u32(timer, next);
        }
    }
    let Some(target) = Actor::at(r.u32(player + TARGET)) else {
        return;
    };
    // Never measure a replacement occupant. Losing a lock leaves the
    // previous ID and exclusion intact until the next search.
    if target.flags(r) & LOST != 0
        || target.id(r) != r.u32(player + TARGET_ID)
        || KEEP.distance(r, actor, target).is_none()
    {
        r.set_u32(player + TARGET, 0);
    }
}
