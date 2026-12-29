//! Authored selectors serve aircraft, turrets, routes and guided shots.
//! They also support friendly targets and a draw from the active list.
use super::{Actor, Cone, Extent, PLAYER, Records, TEAM, active};
use crate::actors::fields::{DAMAGE_KIND, GROUP};
use crate::geometry::Vec3;
use core::mem::{align_of, offset_of, size_of};

const FIRST: u32 = 0;
const RANGE: u32 = 1;
const RANDOM: u32 = 2;
const VISIBLE: u32 = 3;
const SELF: u32 = 6;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Query {
    pub field: u32,
    pub value: u32,
    pub mode: u32,
    pub range: u32,
    pub cutoff: u32,
    pub prefer_priority: u8,
}

const _: () = {
    assert!(size_of::<Query>() == 24 && align_of::<Query>() == 4);
    assert!(offset_of!(Query, prefer_priority) == 20);
};

impl Query {
    fn matches(self, r: Records<'_>, target: Actor) -> bool {
        match self.field {
            1 => u32::from(target.class(r)) == self.value,
            2 => u32::from(target.number(r)) == self.value,
            3 => u32::from(r.u8(target.key() + GROUP)) == self.value,
            4 => u32::from(r.u8(target.key() + TEAM)) == self.value,
            5 => self.value & (1 << (r.u8(target.key() + TEAM) & 31)) != 0,
            7 => target.number(r) & 0x4000 != 0,
            _ => false,
        }
    }

    fn rank(self, r: Records<'_>, target: Actor) -> u8 {
        if self.prefer_priority != 0 {
            r.u8(target.key() + DAMAGE_KIND) & 15
        } else {
            0
        }
    }
}

fn other(r: Records<'_>, target: Actor, source_id: u32) -> bool {
    let id = target.id(r);
    id as i32 > 0 && id != source_id
}

fn accessible(r: Records<'_>, source: Actor, target: Actor) -> bool {
    let flags = target.flags(r);
    flags & 1 == 0 && (flags & 0x20000 == 0 || source.class(r) != PLAYER)
}

pub fn find(
    r: Records<'_>,
    source: Actor,
    query: Query,
    draw: impl FnOnce() -> u32,
    mut blocked: impl FnMut(Vec3, Vec3) -> bool,
) -> Option<Actor> {
    if query.mode == SELF {
        return Some(source);
    }
    let source_id = source.id(r);
    let mut candidates = active::slots(r, Extent::Live).filter(|&target| {
        other(r, target, source_id)
            && target != source
            && accessible(r, source, target)
            && query.matches(r, target)
    });
    match query.mode {
        FIRST => return candidates.next(),
        RANDOM => {
            let population = candidates.count() as u32;
            if population == 0 {
                return None;
            }
            // The first pass controls the draw's modulus. Sample the list
            // length again after the draw and skip both access checks.
            let ordinal = draw() % population;
            return active::slots(r, Extent::Initial)
                .filter(|&target| other(r, target, source_id) && query.matches(r, target))
                .nth(ordinal as usize);
        }
        RANGE | VISIBLE => (),
        _ => return None,
    }

    let cone = Cone::new(query.range, query.cutoff);
    let mut winner = None;
    let mut best = 0;
    let mut limit = cone.radius;
    for target in candidates {
        let rank = query.rank(r, target);
        if rank < best {
            continue;
        }
        let Some(distance) = cone.distance(r, source, target) else {
            continue;
        };
        // A higher priority actor may displace a nearer candidate. On
        // equal priority only a strictly closer contender earns a ray.
        if rank == best && distance >= limit {
            continue;
        }
        if query.mode == VISIBLE && blocked(source.shape().center(r), target.shape().center(r)) {
            continue;
        }
        limit = distance;
        winner = Some(target);
        best = query.rank(r, target);
    }
    winner
}
