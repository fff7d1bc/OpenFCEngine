//! Loose pickups grant on contact. A supply pad remembers the recipient
//! and grants on the next active update. Only health can reach a partner.
use super::{Actor, CLOCK, DELTA, SESSION, interactions::can_use, pilots};
use crate::actors::SESSION_MODE;
use crate::actors::fields;
use crate::{
    contacts::vector,
    geometry::{Vec3, distance2, world_axes},
    records::Records,
    terrain::layer_rank,
    weapons::ammo::{self, Slot},
};

pub mod pad;

const PLAYER: u8 = 1;
const PROXY: u8 = 18;
const CAPTAIN: u8 = 37;
use crate::actors::PLAYER_COUNT;
const BLINK: u32 = 804;
const PROTECTION: u32 = 806;
const NO_INJURY: u32 = 0x40000;
pub(crate) const HEALTH: u32 = 0x20000;
const IMMEDIATE: u32 = 0x1000000;
pub(crate) const ONCE: u32 = 0x2000000;
const FLASH: u32 = 0x2000000;

const EXTENTS: u32 = 180;
const FILTER: u32 = 192;
const VALUE: u32 = 196;
const HEADING: u32 = 198;
pub(crate) const PAYLOAD: u32 = 200;
const PERIOD: u32 = 204;
const ELAPSED: u32 = 208;
const ROTATION: u32 = 212;

pub trait Events {
    fn floor(&self, point: Vec3, rank: i32) -> i32;
    fn meter(&self, block: u32, health: i32);
    fn injury(&self, actor: Actor, previous: i32);
    fn restore(&self, captain: Actor);
    fn retire(&self, item: Actor);
    fn script(&self, program: u32, number: u16, pad: Actor);
    fn effect(&self, recipient: Actor, proxy: Actor);
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
struct Amount {
    // Only an immediate negative value means full health. A periodic
    // award still adds the wrapped product even if it looks negative.
    health: Option<i32>,
    ammo: i32,
}

impl Amount {
    fn immediate(value: i32) -> Self {
        Self {
            health: (value >= 0).then_some(value),
            ammo: value,
        }
    }

    fn periodic(count: i32) -> Self {
        Self {
            health: Some(count.wrapping_mul(2)),
            ammo: count,
        }
    }

    fn heal(self, r: Records<'_>, events: &impl Events, actor: Actor) {
        let a = actor.key();
        let limit = i32::from(r.u16(a + 30) as i16);
        let previous = i32::from(actor.health(r));
        let applied = self
            .health
            .map_or(limit, |n| previous.wrapping_add(n).min(limit));
        r.set_u16(a + 28, applied as u16);
        // The meter receives the full signed sum, before narrowing.
        events.meter(r.u32(a + pilots::BLOCK), applied);
        if r.u8(a + 32) != 0 && actor.flags(r) & NO_INJURY == 0 {
            events.injury(actor, previous);
        }
    }

    fn supply(self, r: Records<'_>, actor: Actor, payload: u32) {
        let player = r.u32(actor.key() + pilots::BLOCK);
        if payload & 0x40000 != 0 {
            r.set_u16(player + BLINK, 13500);
        }
        if payload & 0x80000 != 0 {
            r.set_u16(player + PROTECTION, 6000);
        }
        // Both nibbles include a fourth slot. Its aliases make the bank
        // order observable even though pilots equip only three weapons.
        for bit in 0..8 {
            if payload & (1 << bit) != 0 {
                let slot = Slot::of(r, actor, bit & 3);
                if bit < 4 {
                    ammo::refill(r, slot, self.ammo);
                } else {
                    ammo::boost(r, slot);
                }
            }
        }
    }

    fn award(self, r: Records<'_>, events: &impl Events, recipient: Option<Actor>, payload: u32) {
        // An empty pad recipient leaves both slots eligible for shared
        // health. A saved actor that *became* an ownerless proxy cancels
        // delivery instead. Neither case has a personal recipient.
        let collector = recipient.and_then(|actor| resolve(r, actor));
        if recipient.is_some() && collector.is_none() {
            return;
        }
        // A meter or an injury callback can replace the second player.
        for slot in 0..2 {
            let Some(actor) = Actor::at(r.player_key(slot)) else {
                continue;
            };
            if Some(actor) != collector
                && (r.u32(PLAYER_COUNT) as i32 <= 1 || r.u32(r.u32(SESSION) + SESSION_MODE) != 0)
            {
                continue;
            }
            if payload & HEALTH != 0 {
                self.heal(r, events, actor);
            }
            if Some(actor) == collector {
                self.supply(r, actor, payload);
            }
        }
    }
}

fn resolve(r: Records<'_>, entrant: Actor) -> Option<Actor> {
    if entrant.class(r) == PROXY {
        Actor::at(pilots::owner(r, entrant))
    } else {
        Some(entrant)
    }
}

fn surface(r: Records<'_>, events: &impl Events, actor: Actor, definition: u32) {
    let a = actor.key();
    let rank = layer_rank(r.u8(definition + 36) as i8);
    let floor = events.floor(vector(r, a + 80), rank);
    let height = i32::from(r.u16(definition + 40) as i16) << 4;
    r.set_u32(a + 84, floor.wrapping_add(height) as u32);
    actor.set_flags(r, actor.flags(r) | 0x800001);
}

fn highlight(r: Records<'_>, payload: u8) -> u32 {
    if payload & 0xf0 != 0 && r.u8(CLOCK) & 128 != 0 {
        FLASH
    } else {
        0
    }
}

// The divisor starts with an arithmetic shift of the signed magnitude.
// Divide as unsigned, then wrap the 300-tick product before shifting.
fn period(rate: i32) -> u32 {
    let divisor = (rate.wrapping_abs() >> 1) as u32;
    let scale = 0x8000_0000u32.checked_div(divisor).unwrap_or(0);
    let ticks = scale.wrapping_mul(300) as i32;
    let signed = if rate > 0 {
        ticks
    } else {
        ticks.wrapping_neg()
    };
    (signed >> 16).max(1) as u32
}

fn step(elapsed: i32, interval: i32) -> Option<(i32, i32)> {
    if elapsed < interval {
        None
    } else if interval == 0 {
        // The preview still delivers zero units, including any timers.
        Some((0, elapsed))
    } else {
        Some((
            elapsed.wrapping_div(interval),
            elapsed.wrapping_rem(interval),
        ))
    }
}

pub fn initialize(r: Records<'_>, events: &impl Events, item: Actor, definition: u32) {
    let a = item.key();
    let extent = |axis| r.u16(definition + 42 + 2 * axis) as i16;
    if r.u32(item.shape().key()) == 0 {
        let largest = extent(0).max(extent(1)).max(extent(2));
        r.set_u16(a + 110, largest as u16);
        r.set_u32(a + 104, (largest as u32) << 4);
    }
    r.set_u32(a + FILTER, r.u8(definition + 37).into());
    r.set_u16(a + VALUE, r.u16(definition + 38));
    r.set_u32(a + PAYLOAD, r.u32(definition + 52));
    for axis in 0..3 {
        r.set_u32(a + EXTENTS + 4 * axis, (extent(axis) as u32) << 4);
    }
    r.set_u32(a + PERIOD, period(r.u32(definition + 48) as i32));
    r.set_u32(a + ELAPSED, 0);
    surface(r, events, item, definition);
    let facing = r.u16(definition + 56) as i16;
    if facing >= 0 {
        item.shape()
            .set_basis(r, world_axes(r, facing.into(), 0, 0));
        r.set_u32(a + ROTATION, 0);
    } else {
        let rate = i32::from(r.u16(definition + 58) as i16) * 16;
        r.set_u16(a + HEADING, 0);
        r.set_u32(a + ROTATION, ((rate / 218) >> 4) as u32);
    }
    if r.u32(a + FILTER) == 1 && r.u16(a + VALUE) == PLAYER.into() {
        r.set_u32(a + FILTER, 8); // compare player proxies as players
    }
}

pub fn update(r: Records<'_>, item: Actor, elapsed: u16) {
    let a = item.key();
    if r.u32(a + ROTATION) == 0 {
        return;
    }
    let heading = r
        .u16(a + HEADING)
        .wrapping_add(r.u16(a + ROTATION).wrapping_mul(elapsed))
        & 4095;
    r.set_u16(a + HEADING, heading);
    let shape = item.shape();
    shape.set_basis(r, world_axes(r, heading.into(), 0, 0));
    shape.refresh_center(r);
    let flash = highlight(r, r.u8(a + PAYLOAD));
    if flash != 0 {
        item.set_flags(r, item.flags(r) | flash);
    }
}

fn consume(r: Records<'_>, events: &impl Events, item: Actor) {
    if r.u32(item.key() + PAYLOAD) & ONCE != 0 {
        events.retire(item);
    }
}

pub fn query(r: Records<'_>, events: &impl Events, item: Actor, other: Actor) -> bool {
    let a = item.key();
    if other.class(r) == CAPTAIN && item.health(r) >= 0 {
        let [x, _, z] = item.shape().center(r);
        let [ox, _, oz] = other.shape().center(r);
        if distance2(x.wrapping_sub(ox), z.wrapping_sub(oz)) < 0x3000 {
            if r.u32(a + PAYLOAD) & HEALTH != 0 {
                events.restore(other);
            }
            consume(r, events, item);
        }
        return false;
    }
    can_use(r, r.u8(a + FILTER), r.u16(a + VALUE), other, 0)
}

pub fn collect(r: Records<'_>, events: &impl Events, item: Actor, entrant: Actor) {
    if item.id(r) == 0 {
        return;
    }
    let Some(player) = resolve(r, entrant).filter(|p| p.class(r) == PLAYER) else {
        return;
    };
    let a = item.key();
    for offset in [0, 4, 8] {
        let delta = r
            .u32(a + 80 + offset)
            .wrapping_sub(r.u32(player.key() + fields::POSITION + offset));
        if (delta as i32).wrapping_abs() >= r.u32(a + EXTENTS + offset) as i32 {
            return;
        }
    }
    let payload = r.u32(a + PAYLOAD);
    if payload & IMMEDIATE != 0 {
        Amount::immediate(-1).award(r, events, Some(player), payload);
    } else {
        let elapsed = r.u32(a + ELAPSED).wrapping_add(r.u32(DELTA));
        r.set_u32(a + ELAPSED, elapsed);
        if let Some((count, remainder)) = step(elapsed as i32, r.u32(a + PERIOD) as i32) {
            r.set_u32(a + ELAPSED, remainder as u32);
            Amount::periodic(count).award(r, events, Some(player), payload);
        }
    }
    // Even a contact too early to award can consume a one-shot pickup.
    consume(r, events, item);
}

#[cfg(test)]
mod tests;
