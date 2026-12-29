//! Numbered encounters choose the nearest eligible actor periodically.
//! Player encounters instead visit both player slots on every update.
use super::*;

const PLAYERS_ONLY: u16 = u16::MAX;
const RETRY: u16 = 600;

pub trait Encounters {
    fn draw(&self) -> u32;
    fn contact(&self, r: Records<'_>, region: u32, actor: Actor) -> bool;
    fn release(&self, region: u32);
}

pub(super) fn nearest(r: Records<'_>, region: u32, filter: i16) -> Option<Actor> {
    let origin = Center {
        x: center(r.u16(region)) as u32,
        z: center(r.u16(region + 4)) as u32,
    };
    // Selection keeps both tags on the unsigned actor number. A negative
    // filter therefore never matches. Equal distances keep the first slot.
    active::slots(r, Extent::Initial)
        .filter(|&actor| {
            (actor.id(r) as i32) > 0
                && i32::from(actor.number(r)) == i32::from(filter)
                && !matches!(actor.class(r), class::PLAYER_PROXY | class::COMPOUND_PART)
        })
        .min_by_key(|actor| origin.distance(Center::of(r, actor.key())))
}

fn numbered(
    r: Records<'_>,
    region: u32,
    filter: i16,
    elapsed: u32,
    index: &mut u32,
    host: &impl Encounters,
) -> Option<Actor> {
    let current = Actor::at(r.u32(region + ACTOR));
    if current.is_some_and(|actor| actor.id(r) != r.u32(region + ACTOR_ID)) {
        // Reusing a record with another ID consumes this visit. Keep the
        // old ID until a later search actually acquires a replacement.
        r.set_u32(region + ACTOR, 0);
        r.set_u16(region + DELAY, RETRY);
        return None;
    }
    let mut delay = r.u16(region + DELAY);
    if elapsed as i32 > i32::from(delay) {
        *index = r.active().count().max(0) as u32;
        let best = nearest(r, region, filter);
        if best != current {
            r.set_u32(region + ACTOR, best.map_or(0, Actor::key));
            if let Some(actor) = best {
                r.set_u32(region + ACTOR_ID, actor.id(r));
            }
        }
        // Publish the choice before drawing. An empty scan schedules
        // one interval without charging this tick. A winner adds two.
        delay = delay.wrapping_add(RETRY + (host.draw() & 63) as u16);
        r.set_u16(region + DELAY, delay);
        best?;
        delay = delay.wrapping_add(RETRY);
    }
    r.set_u16(region + DELAY, delay.wrapping_sub(elapsed as u16));
    Actor::at(r.u32(region + ACTOR))
}

fn visit(
    r: Records<'_>,
    region: u32,
    elapsed: u32,
    index: &mut u32,
    host: &impl Encounters,
) -> bool {
    if r.u8(region + PENDING) != 0 {
        return true;
    }
    if r.u8(region + FLAGS) & DISABLED != 0 {
        return false;
    }
    let mut actor = match r.u16(region + FILTER) {
        PLAYERS_ONLY => {
            *index = 0;
            Actor::at(r.player_key(0))
        }
        filter => {
            let Some(actor) = numbered(r, region, filter as i16, elapsed, index, host) else {
                return false;
            };
            Some(actor)
        }
    };
    loop {
        if actor.is_some_and(|a| host.contact(r, region, a)) {
            return true;
        }
        // A script can switch to or from the player filter. A numbered
        // search advances this same cursor by the count of active slots.
        if r.u16(region + FILTER) != PLAYERS_ONLY {
            return false;
        }
        *index += 1;
        if *index >= 2 {
            return false;
        }
        actor = Actor::at(r.player_key(*index));
    }
}

pub fn update(r: Records<'_>, elapsed: u32, host: &impl Encounters) {
    let mut link = HEAD;
    let mut index = 0;
    loop {
        let region = r.u32(link);
        if region == 0 {
            return;
        }
        if visit(r, region, elapsed, &mut index, host) {
            r.set_u32(link, r.u32(region + NEXT));
            host.release(region);
            // Removing the head ends the update. Else reread the live
            // predecessor's link after releasing the consumed encounter.
            if link == HEAD {
                return;
            }
        } else {
            link = region + NEXT;
        }
    }
}
