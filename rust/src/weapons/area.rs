//! Pulses, point shots and chains share live actor links and method 14 delivery.
use super::{
    MINE,
    impact::{PLAYER, SHOT, SPLIT},
};
use crate::{actors::Actor, records::Records};

use crate::geometry::Vec3;
use core::array::from_fn;

pub mod pulse;
pub mod ribbon;

#[cfg_attr(feature = "module-tests", repr(C))]
#[derive(Clone, Copy)]
pub struct Impact {
    pub id: u32,
    pub source: u32,
    pub amount: u16,
    pub kind: u8,
}

pub trait Effects {
    fn impact(&mut self, r: Records<'_>, handler: u32, target: Actor, impact: Impact);
}

fn half(r: Records<'_>, key: u32) -> i32 {
    i32::from(r.u16(key) as i16)
}

pub(super) fn radius(r: Records<'_>, actor: Actor) -> i32 {
    half(r, actor.shape().key() + crate::contacts::RADIUS)
}

pub(super) fn delta(a: Vec3, b: Vec3) -> Vec3 {
    from_fn(|i| a[i].wrapping_sub(b[i]))
}

fn store(r: Records<'_>, key: u32, point: Vec3) {
    for (i, value) in point.into_iter().enumerate() {
        r.set_u32(key + 4 * i as u32, value as u32);
    }
}

const POINTS: u32 = 0x4a2ca8;
const CHAINS: u32 = 0x4a2c50;
const TARGET: u32 = 4;
const SOURCE: u32 = 8;
const POINT_FLAGS: u32 = 42;
const CHAIN_FLAGS: u32 = 40;
const RELEASE: u8 = 1;

fn checked(r: Records<'_>, slot: u32, identity: u32) -> Option<Actor> {
    let actor = Actor::at(r.u32(slot))?;
    if actor.id(r) == r.u32(identity) {
        return Some(actor);
    }
    r.set_u32(slot, 0);
    None
}

// Only release recycles a node. Retirement can invalidate a stored key
// while an effect still needs the rest of that record for its final tick.
pub fn sweep(r: Records<'_>) {
    for (pool, flags) in [(POINTS, POINT_FLAGS), (CHAINS, CHAIN_FLAGS)] {
        let mut previous = 0;
        let mut node = r.u32(pool + 4);
        while node != 0 {
            let next = r.u32(node);
            if r.u8(node + flags) & RELEASE != 0 {
                crate::effects::RecordPool(pool).give_back(r, previous, node);
            } else {
                checked(r, node + TARGET, node + 16);
                checked(r, node + SOURCE, node + 20);
                previous = node;
            }
            node = next;
        }
    }
}
