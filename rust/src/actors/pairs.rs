//! Contact pairs visit each actor's live handler. A failed detailed test
//! is still a near miss, which can drive a nearest-actor response.
#![forbid(unsafe_code)]
use super::{Actor, Records, class};
use crate::contacts::{bounds_overlap, contact_ring, model_overlap};
use crate::geometry::distance2;

const SHAPES: u32 = 0x200;
const NEIGHBOR: u32 = 0x2000;
const QUERY: u32 = 0x800000;
const PLAYER_CONTACT: u32 = 0x40000040;
const RANGE: i32 = 0x4000;
const PUSH_RANGE: i32 = 0x1800;
use crate::actors::fields::{NEAREST, NEAREST_GAP};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Query {
    Pickup,
    Supply,
    Projectile,
    Common,
    Decided(bool),
    Ask,
}

/// Pure queries can return a decision directly. Other handlers run before
/// the geometry test, so a pickup may retire or a pad may start its timer.
pub fn query(r: Records<'_>, handler: u32, actor: Actor, other: Actor) -> Query {
    use super::handler as h;
    use super::pilots;
    Query::Decided(match handler {
        h::PLAYER => pilots::can_touch(r, actor, other.key()),
        h::PLAYER_PROXY => pilots::owner(r, actor) != other.key(),
        h::ANIMATED
        | h::FLIGHT
        | h::MOVING_SUPPORT
        | h::FIXED_SUPPORT
        | h::CARRIER
        | h::PLATFORM
        | h::RIG
        | h::FIELD
        | h::SQUAD
        | h::FORCE
        | h::STRATEGIST
        | h::REMAINS => return Query::Common,
        h::PICKUP => return Query::Pickup,
        h::SUPPLY_PAD => return Query::Supply,
        h::AIMING | h::LINKED_MODEL | h::CLASS_13 | h::TRIGGER | h::TELEPORT | h::COMPOUND_PART => {
            return Query::Ask;
        }
        h::SHOT | h::SPLIT | h::MINE => return Query::Projectile,
        _ => false,
    })
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Receiver {
    Pickup,
    Projectile,
    Vehicle,
    Player(Actor),
    Ignore,
    Actor,
}

/// Resolve again for *each* half of the contact. Damage to one actor can
/// switch the other's handler or replace the owner of its proxy.
pub fn recipient(r: Records<'_>, handler: u32, actor: Actor) -> Receiver {
    use super::handler as h;
    match handler {
        h::SHOT | h::SPLIT | h::MINE => Receiver::Projectile,
        h::PICKUP => Receiver::Pickup,
        h::ANIMATED => Receiver::Vehicle,
        h::PLAYER => Receiver::Player(actor),
        h::PLAYER_PROXY => {
            Actor::at(super::pilots::owner(r, actor)).map_or(Receiver::Ignore, Receiver::Player)
        }
        h::LOST_PLAYER
        | h::LOST_PROXY
        | h::VIDEO
        | h::MARKER
        | h::ACTIVATION_CENTER
        | h::BREAKUP => Receiver::Ignore,
        _ => Receiver::Actor,
    }
}

pub trait Events {
    fn accepts(&mut self, actor: Actor, handler: u32, other: Actor) -> bool;
    fn hit(&mut self, actor: Actor, handler: u32, other: Actor, parts: u32);
}

fn remember(r: Records<'_>, a: Actor, b: Actor) {
    let (player, other) = if a.class(r) == class::PLAYER {
        (a, b)
    } else {
        (b, a)
    };
    let ring = contact_ring(player.player_slot(r) as i8 as u32);
    let cursor = r.u8(ring);
    let slot = ring + 4 + 8 * u32::from(cursor % 8);
    r.set_u8(ring, cursor.wrapping_add(1));
    let id = other.id(r);
    r.set_u32(slot + 4, other.key());
    r.set_u32(slot, id);
}

fn nearest(r: Records<'_>, actor: Actor, other: Actor, distance: i32) {
    let previous = r.u16(actor.key() + NEAREST_GAP) as i16;
    if distance < i32::from(previous) && other.flags(r) & NEIGHBOR != 0 {
        r.set_u16(actor.key() + NEAREST_GAP, distance as u16);
        r.set_u32(actor.key() + NEAREST, other.key());
    }
}

struct Approach {
    horizontal: i32,
    vertical: i32,
    gap: i32,
}

impl Approach {
    fn between(r: Records<'_>, a: Actor, b: Actor) -> Option<Self> {
        let first = a.shape();
        let second = b.shape();
        let [x, y, z] = first.center(r);
        let [bx, by, bz] = second.center(r);
        let horizontal = distance2(x.wrapping_sub(bx), z.wrapping_sub(bz));
        let radius = first.volume_radius(r).wrapping_add(second.volume_radius(r));
        if horizontal.wrapping_sub(radius) >= RANGE {
            return None;
        }
        // Preserve the intermediate rounding. A single 3D length can
        // change which of two neighbors is closer by one world unit.
        let vertical = y.wrapping_sub(by);
        let gap = distance2(vertical, horizontal).wrapping_sub(radius);
        (gap < RANGE).then_some(Self {
            horizontal,
            vertical,
            gap,
        })
    }
    fn keep_for_player(&self, flags: u32) -> bool {
        const BOTH: u32 = SHAPES | PLAYER_CONTACT;
        flags & BOTH == BOTH && self.gap < PUSH_RANGE
    }
    fn shapes(&self, flags: u32) -> bool {
        flags & SHAPES != 0 && self.gap < 0
    }
}

fn approach(r: Records<'_>, events: &mut impl Events, first: Actor, second: Actor, flags: u32) {
    let Some(range) = Approach::between(r, first, second) else {
        return;
    };
    if range.keep_for_player(flags) {
        remember(r, first, second);
    }
    let mut distance = range.gap;
    if range.shapes(flags) {
        let a = first.shape();
        let b = second.shape();
        if bounds_overlap(r, a, b, range.horizontal, range.vertical) {
            let hit = model_overlap(r, a.key(), b.key());
            if hit != 0 {
                events.hit(first, first.handler(r), second, hit);
                events.hit(second, second.handler(r), first, hit.rotate_left(16));
                return;
            }
        }
        // Overlapping volumes with disjoint parts count as distance zero.
        distance = 0;
    }
    nearest(r, first, second, distance >> 8);
    nearest(r, second, first, distance >> 8);
}

/// Advance the link before a callback can splice the underlying list.
/// The next node's contents remain live until the next iteration.
fn take(r: Records<'_>, cursor: &mut u32) -> Option<Actor> {
    let link = *cursor;
    if link == 0 {
        return None;
    }
    let value = r.u32(link);
    *cursor = r.u32(link + 4);
    Actor::at(value)
}

pub fn compare(r: Records<'_>, events: &mut impl Events, mut head: u32, neighbor: Option<u32>) {
    while let Some(first) = take(r, &mut head) {
        let initial = first.flags(r);
        // Same cell starts at the remaining tail. Across cells the
        // entire neighboring list applies to every actor in this one.
        let mut cursor = neighbor.unwrap_or(head);
        while let Some(second) = take(r, &mut cursor) {
            let flags = initial | second.flags(r);
            if flags & (SHAPES | NEIGHBOR) == 0 {
                continue;
            }
            if initial & QUERY != 0 && !events.accepts(first, first.handler(r), second) {
                continue;
            }
            // The first reply can change the second actor's query bit.
            // Geometry still uses the flags observed before both calls.
            if second.flags(r) & QUERY != 0 && !events.accepts(second, second.handler(r), first) {
                continue;
            }
            approach(r, events, first, second, flags);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    #[test]
    fn player_filter_and_contact_follow_the_current_pair() {
        use super::super::handler as h;
        fixture(0x410000, 65536, |r| {
            let pilot = Actor::at(0x410100).unwrap();
            let proxy = Actor::at(0x410300).unwrap();
            let tank = Actor::at(0x410500).unwrap();
            r.set_u32(pilot.key() + 220, proxy.key());
            r.set_u32(proxy.key() + 180, pilot.key());
            r.set_u32(pilot.key() + 196, tank.key());
            assert_eq!(query(r, h::PLAYER, pilot, tank), Query::Decided(false));
            assert_eq!(query(r, h::PLAYER, pilot, proxy), Query::Decided(false));
            assert_eq!(
                query(r, h::PLAYER_PROXY, proxy, pilot),
                Query::Decided(false)
            );
            assert_eq!(query(r, h::PLAYER_PROXY, proxy, tank), Query::Decided(true));
            r.set_u32(pilot.key() + 196, 0);
            assert_eq!(query(r, h::PLAYER, pilot, tank), Query::Decided(true));
            assert_eq!(
                recipient(r, h::PLAYER_PROXY, proxy),
                Receiver::Player(pilot)
            );
            assert_eq!(recipient(r, h::LOST_PROXY, proxy), Receiver::Ignore);
            assert_eq!(recipient(r, h::LOST_PLAYER, pilot), Receiver::Ignore);
            assert_eq!(query(r, h::PICKUP, tank, pilot), Query::Pickup);
            assert_eq!(recipient(r, h::PICKUP, tank), Receiver::Pickup);
            assert_eq!(query(r, h::SUPPLY_PAD, tank, pilot), Query::Supply);
            assert_eq!(query(r, h::MARKER, tank, pilot), Query::Decided(false));
            assert_eq!(query(r, h::ANIMATED, tank, pilot), Query::Common);
        })
    }

    #[test]
    fn distances_use_open_boundaries_and_both_history_bits() {
        let all = PLAYER_CONTACT | SHAPES;
        let range = |gap| Approach {
            gap,
            horizontal: 0,
            vertical: 0,
        };
        assert!(!range(6144).keep_for_player(all));
        assert!(range(6143).keep_for_player(all));
        assert!(!range(0).keep_for_player(0x240));
        assert!(!range(0).keep_for_player(0x40000200));
        assert!(!range(0).shapes(all));
        assert!(range(i32::MIN).shapes(all));
        assert!(!range(-1).shapes(NEIGHBOR | PLAYER_CONTACT));
    }
    #[test]
    fn both_range_tests_must_pass() {
        fixture(0x10000, 0x10000, |r| {
            let a = Actor::at(0x11000).unwrap();
            let b = Actor::at(0x12000).unwrap();
            for axis in [92, 96, 100] {
                r.set_u32(a.key() + axis, 16383);
                assert_eq!(Approach::between(r, a, b).unwrap().gap, 16383);
                r.set_u32(a.key() + axis, 16384);
                assert!(Approach::between(r, a, b).is_none());
                r.set_u32(a.key() + axis, 0);
            }
            // Neighbor gaps stay signed. A tie must not replace the first match.
            b.set_flags(r, NEIGHBOR);
            nearest(r, a, b, -2);
            let c = Actor::at(0x13000).unwrap();
            c.set_flags(r, NEIGHBOR);
            nearest(r, a, c, -2);
            assert_eq!(r.u32(a.key() + NEAREST), b.key());
            assert_eq!(r.u16(a.key() + NEAREST_GAP) as i16, -2);
        })
    }
}
