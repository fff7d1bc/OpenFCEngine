//! Class 95 places a region at an authored X and Z on a terrain layer.
//! The live record keeps a script key and a full ID for its current actor.

#![forbid(unsafe_code)]

use crate::{
    catalogue::definitions::ActorResource, contacts::vector, geometry::Vec3, records::Records,
    terrain,
};

use crate::actors::{
    Actor,
    active::{self, Extent},
    class, pilots,
    selection::Center,
    storage::RETIRING,
};
mod encounters;
pub use encounters::{Encounters, update};

#[cfg(test)]
mod tests;

const RETIRE: u8 = 1;
const REPEAT: u8 = 2;
const CHECK_PLAYER: u8 = 4;
const DISABLED: u8 = 0x10;

pub(crate) const HEAD: u32 = 0x4a05ac;
pub(crate) const ID: u32 = 8;
const HALF: u32 = 12;
const FILTER: u32 = 18;
const FLAGS: u32 = 20;
const PENDING: u32 = 21;
const DELAY: u32 = 22;
pub(crate) const SCRIPT: u32 = 24;
const ACTOR: u32 = 28;
const ACTOR_ID: u32 = 32;
pub(crate) const NEXT: u32 = 36;
const BYTES: u32 = 40;

pub trait Placement {
    fn allocate(&self, bytes: u32) -> u32;
    fn ranked(&self, r: Records<'_>, point: Vec3, rank: i32) -> i32;
    fn draw(&self) -> u32;
}

pub fn fc_load_mission_region(
    r: Records<'_>,
    actor: &ActorResource,
    host: &impl Placement,
) -> bool {
    if actor.bytes < 30 {
        return false;
    }
    let region = host.allocate(BYTES);
    if region == 0 {
        return false;
    }
    let data = actor.definition;
    r.set_u32(region + NEXT, r.u32(HEAD));
    r.set_u32(HEAD, region);
    r.set_u32(region + SCRIPT, r.u32(actor.item + 36));
    r.set_u32(region + ID, r.u32(data));
    let point = vector(r, data + 8);
    r.set_u16(region, (point[0] >> 8) as u16);
    r.set_u16(region + 4, (point[2] >> 8) as u16);
    let rank = terrain::layer_rank(r.u8(data + 26) as i8);
    let floor = host.ranked(r, point, rank);
    r.set_u16(region + 2, (floor >> 8) as u16);
    // File lengths are Z, X, Y. Store X, Y, Z half extents, rounded
    // toward zero even for odd negative values.
    for (field, source) in [(0, 22), (2, 24), (4, 20)] {
        r.set_u16(region + HALF + field, half_extent(r.u16(data + source)));
    }
    r.set_u16(region + FILTER, r.u16(data + 28));
    r.set_u8(region + FLAGS, r.u8(data + 27));
    r.set_u32(region + ACTOR, 0);
    r.set_u32(region + ACTOR_ID, u32::MAX);
    r.set_u8(region + PENDING, 0);
    r.set_u16(region + DELAY, (host.draw() & 255) as u16);
    true
}

pub fn message(r: Records<'_>, id: u32, command: u32, value: u32) {
    if command != 124 {
        return;
    }
    let mut region = r.u32(HEAD);
    while region != 0 && r.u32(region + ID) != id {
        region = r.u32(region + NEXT);
    }
    if region == 0 {
        return;
    }
    // Commands use the full argument. Enabling an encounter clears its
    // delay but cannot cancel a removal that has already been requested.
    match value {
        0 => r.set_u8(region + FLAGS, r.u8(region + FLAGS) | DISABLED),
        1 => {
            r.set_u16(region + DELAY, 0);
            r.set_u8(region + FLAGS, r.u8(region + FLAGS) & !DISABLED);
        }
        _ => r.set_u8(region + PENDING, 1),
    }
}

fn half_extent(length: u16) -> u16 {
    ((length as i16) / 2) as u16
}

fn extent(half: u16) -> i32 {
    i32::from(half as i16) << 4
}

fn center(stored: u16) -> i32 {
    i32::from(stored as i16) << 8
}

fn inside(coord: i32, origin: u16, half: u16, radius: i32) -> bool {
    // The camera accepts the boundary. An actor must cross it, and
    // overflow is tested only after subtracting both extent and radius.
    center(origin)
        .wrapping_sub(coord)
        .wrapping_abs()
        .wrapping_sub(extent(half))
        .wrapping_sub(radius)
        < 0
}

/// Return true for a consumed region. Scripts can change the actor's
/// class and retirement can change whether this encounter repeats.
pub fn contact(
    r: Records<'_>,
    region: u32,
    actor: Actor,
    run: impl FnOnce(u32, u32),
    retire: impl FnOnce(Actor),
) -> bool {
    let radius = actor.shape().volume_radius(r);
    let point = actor.position(r);
    for axis in [0, 2, 1] {
        let field = region + 2 * axis as u32;
        if !inside(point[axis], r.u16(field), r.u16(field + HALF), radius) {
            return false;
        }
    }
    if actor.class(r) == class::PLAYER
        && r.u8(region + FLAGS) & CHECK_PLAYER != 0
        && !pilots::use_pressed(r, actor)
    {
        return false;
    }
    let script = r.u32(region + SCRIPT);
    if script != 0 {
        run(script, u32::from(actor.number(r) & 0x7fff));
    }
    if actor.class(r) != class::PLAYER && r.u8(region + FLAGS) & RETIRE != 0 {
        actor.set_flags(r, actor.flags(r) | RETIRING);
        retire(actor);
    }
    r.u8(region + FLAGS) & REPEAT == 0
}
