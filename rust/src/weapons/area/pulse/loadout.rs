//! Each equipped pulse owns a dome and a record in one of four slots.
//! Construction publishes the slot last. A failed dome returns its record
//! to the pool without exposing it to the next tick.
use super::*;
use crate::{
    contacts::RADIUS as MODEL_RADIUS,
    weapons::area::{CHAINS, POINTS},
};

const BYTES: u32 = 432;
const DOME_FLAGS: u32 = 24;
const TRIGGER_INTERVAL: u32 = 10;
const TRIGGER_AMOUNT: u32 = crate::weapons::AMOUNT;

pub trait Storage {
    fn allocate(&self, bytes: u32) -> u32;
    fn release(&self, key: u32);
    fn dome(&self, r: Records<'_>, size: i16, flags: u8) -> u32;
    fn release_dome(&self, r: Records<'_>, key: u32);
    fn create_pool(&self, r: Records<'_>, key: u32, stride: u32, capacity: u32);
    fn release_pool(&self, r: Records<'_>, key: u32);
}

pub fn begin(r: Records<'_>, host: &impl Storage) {
    r.set_u16(LAST, u16::MAX);
    host.create_pool(r, POINTS, 56, 10);
    host.create_pool(r, CHAINS, 96, 10);
    for slot in slots() {
        r.set_u32(slot, 0);
    }
    r.set_u32(super::super::ribbon::PENDING, 0);
}

pub fn release(r: Records<'_>, host: &impl Storage, key: u32) {
    host.release_dome(r, r.u32(key));
    host.release(key);
}

pub fn end(r: Records<'_>, host: &impl Storage) {
    host.release_pool(r, POINTS);
    host.release_pool(r, CHAINS);
    for slot in slots() {
        let key = r.u32(slot);
        if key != 0 {
            release(r, host, key);
            r.set_u32(slot, 0);
        }
    }
}

fn palette(player: bool, boost: bool) -> ([u8; 3], [u8; 3]) {
    match (player, boost) {
        (false, _) => ([96, 48, 0], [127, 127, 127]),
        (true, false) => ([64, 64, 64], [96, 48, 0]),
        (true, true) => ([64, 64, 96], [127, 96, 0]),
    }
}

fn boosted(r: Records<'_>, owner: Actor, index: u32) -> bool {
    Slot::of(r, owner, index).rounds(r, Bank::Boost) > 0
}

pub fn reserve(r: Records<'_>, host: &impl Storage, owner: Actor, index: u32) -> Option<u32> {
    let slot = slots().find(|&slot| r.u32(slot) == 0)?;
    let key = host.allocate(BYTES);
    if key == 0 {
        return None;
    }
    let player = owner.class(r) == PLAYER;
    let boost = player && boosted(r, owner, index);
    let dome = if player {
        host.dome(r, 256, 9)
    } else {
        host.dome(r, 512, 13)
    };
    if dome == 0 {
        host.release(key);
        return None;
    }
    r.set_u32(key, dome);
    let (base, flash) = palette(player, boost);
    for (field, color) in [(FLASH_COLOR, flash), (COLOR, base)] {
        for (i, component) in color.into_iter().enumerate() {
            r.set_u8(key + field + i as u32, component);
        }
    }
    r.set_u32(key + OWNER, owner.key());
    r.set_u32(key + OWNER + 4, owner.id(r));
    r.set_u16(key + FLAGS, 0);
    r.set_u32(key + EXPIRY, 0);
    r.set_u16(
        key + GOAL,
        r.u16(owner.shape().key() + MODEL_RADIUS).wrapping_mul(2),
    );
    r.set_u16(key + RADIUS, 0);
    r.set_u16(key + VELOCITY, 0);
    r.set_u16(key + AMOUNT, 0);
    r.set_u32(key + NEXT_DRAIN, 0);
    r.set_u32(key + WEAPON, index);
    r.set_u8(key + FLASH, 0);
    for endpoint in (Pulse { r, key }).endpoints() {
        // Only the first lane of each angle pair is initialized here.
        r.set_u32(endpoint + 20, 0);
        r.set_u16(endpoint + 12, 0);
        r.set_u16(endpoint + 16, 0);
        r.set_u8(endpoint + 24, 1);
        r.set_u8(endpoint + 25, 0);
        store(r, endpoint, [0, 0, 65536]);
    }
    r.set_u32(slot, key);
    Some(key)
}

fn set_amount(r: Records<'_>, key: u32, amount: u32) {
    let goal = r.u16(amount + 2) as i16;
    r.set_u16(key + GOAL, goal as u16);
    let limit = r.u16(amount + 4) as i16;
    r.set_u16(key + LIMIT, limit as u16);
    if limit < goal {
        r.set_u16(key + LIMIT, (i32::from(goal) * 8 / 5) as u16);
    }
    r.set_u16(key + AMOUNT, r.u16(amount));
}

/// Actor pulses extend a deadline. Only an active player pulse commits a
/// round. A repeated press before expiry leaves the active bit unchanged.
pub fn trigger(
    r: Records<'_>,
    host: &impl Storage,
    owner: Actor,
    amount: u32,
    variant: Option<u32>,
) -> bool {
    let current = slots()
        .map(|slot| r.u32(slot))
        .find(|&key| key != 0 && r.u32(key + OWNER) == owner.key());
    let key = match current {
        Some(key) => key,
        None => {
            let Some(key) = reserve(r, host, owner, 0) else {
                return false;
            };
            set_amount(r, key, amount);
            key
        }
    };
    let flags = key + FLAGS;
    let now = r.u32(CLOCK);
    let player = owner.class(r) == PLAYER;
    let Some(variant) = variant.filter(|_| player) else {
        r.set_u16(flags, r.u16(flags) | u16::from(ACTIVE));
        r.set_u32(key + EXPIRY, now.wrapping_add(120));
        return false;
    };
    if now as i32 > r.u32(key + EXPIRY) as i32 {
        r.set_u16(flags, r.u16(flags) ^ u16::from(ACTIVE));
    }
    let expiry = r.u32(CLOCK).wrapping_add(60);
    let active = r.u8(flags) & ACTIVE != 0;
    r.set_u32(key + EXPIRY, expiry);
    if !active {
        return false;
    }
    let interval = r.u16(variant + TRIGGER_INTERVAL) as i16;
    let index = r.u32(key + WEAPON);
    r.set_u32(key + INTERVAL, i32::from(interval) as u32);
    let boost = boosted(r, owner, index);
    let mask = r.u32(key) + DOME_FLAGS;
    if boost {
        r.set_u8(flags, r.u8(flags) | LINKS);
        r.set_u8(mask, r.u8(mask) & !FORWARD);
    } else {
        r.set_u16(flags, r.u16(flags) & !u16::from(LINKS));
        r.set_u8(mask, r.u8(mask) | FORWARD);
    }
    set_amount(r, key, variant + TRIGGER_AMOUNT);
    true
}

#[cfg(test)]
mod tests;
