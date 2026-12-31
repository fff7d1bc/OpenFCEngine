//! A pulse has two clocks. Expiry gates ammo use. A separate deadline on
//! each endpoint gates its turn, including four draws from the primary ring.
use super::{Effects, Impact, delta, half, radius, store};
use crate::weapons::ammo::{Bank, Slot};
use crate::{
    actors::{
        Actor, CLOCK,
        active::{self, Extent},
        class::{MINE, PLAYER, SHOT, SPLIT},
    },
    contacts::vector,
    geometry::{self, Vec3},
    records::Records,
};
use core::array::from_fn;

pub mod loadout;

const SLOTS: u32 = 0x4a2c98;
const LAST: u32 = 0x4a2c90;

fn slots() -> impl Iterator<Item = u32> {
    (0..4).map(|i| SLOTS + 4 * i)
}

const OWNER: u32 = 4;
const EXPIRY: u32 = 12;
const INTERVAL: u32 = 16;
const NEXT_DRAIN: u32 = 20;
const BASIS: u32 = 24;
const POSITION: u32 = 60;
const RADIUS: u32 = 72;
const VELOCITY: u32 = 74;
const GOAL: u32 = 76;
const LIMIT: u32 = 78;
const AMOUNT: u32 = 80;
const FLAGS: u32 = 82;
const WEAPON: u32 = 84;
const COLOR: u32 = 424;
const FLASH_COLOR: u32 = 427;
const FLASH: u32 = 430;

const ACTIVE: u8 = 1;
const LINKS: u8 = 4;
const FORWARD: u8 = 4;
const HALF_STEPS: u8 = 1;
const PENDING: u8 = 1;

/// Each viewport consumes one flash draw. The colour's fourth byte
/// overlaps the counter, so read it after publishing the decrement.
pub(crate) fn visible(r: Records<'_>, mut draw: impl FnMut(u32, u32, u16, u32)) {
    for slot in slots() {
        let key = r.u32(slot);
        if key == 0 || r.u8(key + FLAGS) & ACTIVE == 0 {
            continue;
        }
        let remaining = r.u8(key + FLASH) as i8;
        let colour = if remaining > 0 {
            r.set_u8(key + FLASH, (remaining - 1) as u8);
            FLASH_COLOR
        } else {
            COLOR
        };
        draw(
            r.u32(key),
            key + BASIS,
            r.u16(key + RADIUS),
            r.u32(key + colour),
        );
    }
}

#[derive(Clone, Copy)]
pub enum Strand {
    Delayed,
    Turn,
    Link,
}

pub trait Host: Effects {
    fn draw(&mut self) -> u32;
    fn release(&mut self, r: Records<'_>, pulse: u32);
    fn repeat(&mut self, actor: Actor, event: u32);
    fn fixed(&mut self, r: Records<'_>, point: Vec3, radius: u16) -> u32;
    fn attached(&mut self, r: Records<'_>, actor: Actor) -> u32;
    fn strand(&mut self, r: Records<'_>, head: u32, tail: u32, style: Strand);
}

fn hit(r: Records<'_>, host: &mut impl Host, actor: Actor, owner: Actor, amount: u16) {
    host.impact(
        r,
        actor.handler(r),
        actor,
        Impact {
            id: u32::from(owner.number(r)),
            source: owner.key(),
            amount,
            kind: 8,
        },
    );
}

fn delayed(r: Records<'_>, host: &mut impl Host, elapsed: u32) {
    const TARGET: u32 = 0x4a2c68;
    const SOURCE: u32 = 0x4a2c6c;
    const END: u32 = 0x4a2c78;
    const ORIGIN: u32 = 0x4a2c84;
    let remaining = r.u16(LAST) as i16;
    if remaining < 0 {
        return;
    }
    let target = super::checked(r, TARGET, TARGET + 8);
    let source = super::checked(r, SOURCE, SOURCE + 8);
    let remaining = remaining.wrapping_sub(elapsed as i16);
    r.set_u16(LAST, remaining as u16);
    if remaining >= 0 || target.is_none() || source.is_none() {
        return;
    }
    let head = host.fixed(r, vector(r, ORIGIN), 256);
    let tail = host.fixed(r, vector(r, END), 256);
    host.strand(r, head, tail, Strand::Delayed);
    let target = Actor::at(r.u32(TARGET)).expect("delayed target");
    let distance = geometry::distance3(delta(vector(r, END), target.shape().center(r)));
    if distance < (radius(r, target) + half(r, LAST + 4)) << 4 {
        let owner = Actor::at(r.u32(SOURCE)).expect("delayed source");
        hit(r, host, target, owner, r.u16(LAST + 2));
    }
}

fn advance_angle(r: Records<'_>, key: u32, lane: u32, draw: u32) -> u32 {
    let angle = r.u16(key + 2 * (lane ^ 1));
    let cell = key + 2 * lane;
    r.set_u16(cell, angle.wrapping_add(((draw as i32) >> 22) as u16));
    cell
}

fn reflect(r: Records<'_>, cell: u32, limit: i16) {
    let angle = r.u16(cell) as i16;
    let diff = limit.wrapping_sub(angle);
    if diff < 0 {
        r.set_u16(cell, limit.wrapping_add(diff) as u16);
    } else if limit.wrapping_add(angle) < 0 {
        r.set_u16(cell, (-2 * limit).wrapping_sub(angle) as u16);
    }
}

// Only the forward column of the world rotation is used. An isolated
// axis keeps the low two bits that a composed rotation discards.
fn direction(r: Records<'_>, yaw: u16, pitch: u16) -> Vec3 {
    let wave = |angle| {
        if angle == 0 {
            (0, 65536)
        } else {
            geometry::sincos(r, angle)
        }
    };
    let (sx, cx) = wave(pitch);
    let (sy, cy) = wave(yaw);
    if yaw == 0 {
        [0, -sx, cx]
    } else if pitch == 0 {
        [sy, 0, cy]
    } else {
        [
            ((cx >> 2) * (sy >> 2)) >> 12,
            -sx,
            ((cx >> 2) * (cy >> 2)) >> 12,
        ]
    }
}

struct Pulse<'a> {
    r: Records<'a>,
    key: u32,
}

// The radial displacement drops four bits before multiplication.
// Its intermediate product wraps at 32 bits.
fn endpoint_product(axis: i32, radius: i32) -> i32 {
    (axis >> 4).wrapping_mul(radius)
}

impl Pulse<'_> {
    fn owner(&self) -> Actor {
        Actor::at(self.r.u32(self.key + OWNER)).expect("active pulse owner")
    }

    fn dome(&self) -> u8 {
        self.r.u8(self.r.u32(self.key) + 24)
    }

    fn position(&self) -> Vec3 {
        vector(self.r, self.key + POSITION)
    }

    fn endpoints(&self) -> impl Iterator<Item = u32> {
        (0..12).map(|i| self.key + 88 + 28 * i)
    }

    fn displacement(&self, endpoint: u32) -> Vec3 {
        let r = self.r;
        let radius = half(r, self.key + RADIUS);
        let point = vector(r, endpoint).map(|axis| endpoint_product(axis, radius) >> 8);
        let basis = from_fn(|i| vector(r, self.key + BASIS + 12 * i as u32));
        geometry::rotate(&basis, point)
    }

    fn point(&self, offset: Vec3) -> Vec3 {
        let origin = self.position();
        from_fn(|i| offset[i].wrapping_add(origin[i]))
    }

    fn turn(&self, host: &mut impl Host, endpoint: u32) {
        let r = self.r;
        if r.u32(CLOCK) as i32 <= r.u32(endpoint + 20) as i32 {
            return;
        }
        let lane = u32::from(r.u8(endpoint + 24));
        let wait = 63 + (host.draw() & 127);
        r.set_u32(endpoint + 20, r.u32(CLOCK).wrapping_add(wait));
        let head = host.fixed(r, self.point(self.displacement(endpoint)), 16);
        let yaw = advance_angle(r, endpoint + 12, lane, host.draw());
        let pitch = advance_angle(r, endpoint + 16, lane, host.draw());
        if self.dome() & FORWARD != 0 {
            reflect(r, yaw, 0x400);
        }
        if self.dome() & HALF_STEPS != 0 {
            reflect(r, pitch, 0x200);
        }
        store(r, endpoint, direction(r, r.u16(yaw), r.u16(pitch)));
        let tail = host.fixed(r, self.point(self.displacement(endpoint)), 16);
        host.strand(r, head, tail, Strand::Turn);
        r.set_u8(endpoint + 24, (lane ^ 1) as u8);
        if host.draw() & 7 == 7 {
            r.set_u8(endpoint + 25, r.u8(endpoint + 25) | PENDING);
        }
    }

    fn advance(&self, host: &mut impl Host, owner: Actor, radius: i32, elapsed: u32) {
        let r = self.r;
        let velocity = half(r, self.key + VELOCITY);
        let force = 2 * (half(r, self.key + GOAL) - radius) - 8 * velocity;
        let next = velocity + (force.wrapping_mul(elapsed as i32) >> 8);
        r.set_u16(self.key + VELOCITY, next as u16);
        r.set_u16(self.key + RADIUS, (radius + next) as u16);
        let pose = owner.shape().pose(r);
        for (i, column) in pose.basis.into_iter().enumerate() {
            store(r, self.key + BASIS + 12 * i as u32, column);
        }
        store(r, self.key + POSITION, pose.origin);
        if owner.class(r) == PLAYER {
            r.set_u32(
                self.key + POSITION + 4,
                pose.origin[1].wrapping_add(4096) as u32,
            );
        } else {
            store(r, self.key + POSITION, owner.shape().socket(r, 0));
        }
        for endpoint in self.endpoints() {
            self.turn(host, endpoint);
        }
    }

    fn deactivate(&self) {
        let key = self.key + FLAGS;
        self.r.set_u16(key, self.r.u16(key) & !u16::from(ACTIVE));
    }

    fn drain(&self, host: &mut impl Host) {
        let r = self.r;
        let now = r.u32(CLOCK) as i32;
        if now <= r.u32(self.key + EXPIRY) as i32 {
            return;
        }
        let owner = self.owner();
        if owner.class(r) != PLAYER {
            self.deactivate();
            return;
        }
        if now <= r.u32(self.key + NEXT_DRAIN) as i32 {
            return;
        }
        let slot = || Slot::of(r, owner, r.u32(self.key + WEAPON));
        let boost = slot().rounds(r, Bank::Boost);
        let bank = Bank::ready(boost);
        // Sound follows the gun even when another weapon slot drains.
        let gun = Slot::of(r, owner, 0);
        host.repeat(owner, 50 + u32::from(gun.rounds(r, Bank::Boost) > 0));
        let mut amount = if bank == Bank::Boost {
            boost
        } else {
            slot().rounds(r, bank)
        };
        if amount > 0 {
            amount -= 1;
        }
        if amount <= 0 {
            self.deactivate();
        }
        r.set_u16(slot().amount(bank), amount as u16);
        r.set_u32(
            self.key + NEXT_DRAIN,
            r.u32(CLOCK).wrapping_add(r.u32(self.key + INTERVAL)),
        );
    }

    fn candidate(&self, actor: Actor, reach: i32) -> Option<bool> {
        let r = self.r;
        if actor.team(r) == self.owner().team(r) || actor.flags(r) & 0x1000084 != 0 {
            return None;
        }
        let bound = half(r, self.key + LIMIT) << 4;
        let offset = delta(actor.shape().center(r), self.position());
        if offset.iter().any(|x| x.wrapping_abs() >= bound) {
            return None;
        }
        if self.dome() & FORWARD != 0 && geometry::dot(offset, vector(r, self.key + BASIS + 24)) < 0
        {
            return None;
        }
        Some(in_range(offset, radius(r, actor), reach))
    }

    fn link(&self, host: &mut impl Host, actor: Actor) -> bool {
        let r = self.r;
        if r.u8(self.key + FLAGS) & LINKS == 0 {
            return false;
        }
        let Some(endpoint) = self.endpoints().find(|&p| r.u8(p + 25) & PENDING != 0) else {
            return false;
        };
        let direction = self.displacement(endpoint);
        if self.dome() & FORWARD == 0 {
            let offset = delta(actor.position(r), self.position());
            if geometry::dot(direction, offset) < 0 {
                return false;
            }
        }
        r.set_u8(endpoint + 25, r.u8(endpoint + 25) & !PENDING);
        let head = host.fixed(r, self.point(direction), 24);
        let tail = host.attached(r, actor);
        host.strand(r, head, tail, Strand::Link);
        true
    }

    fn impact(&self, host: &mut impl Host, actor: Actor) {
        let r = self.r;
        let amount = match actor.class(r) {
            SHOT | SPLIT | MINE => {
                if r.u8(self.key + FLAGS) & LINKS != 0 {
                    1000
                } else if host.draw() & 7 == 7 {
                    300
                } else {
                    0
                }
            }
            _ => r.u16(self.key + AMOUNT),
        };
        hit(r, host, actor, self.owner(), amount);
    }

    fn scan(&self, host: &mut impl Host, reach: i32) {
        let r = self.r;
        let mut first = true;
        for actor in active::participants(r, Extent::Live) {
            let Some(direct) = self.candidate(actor, reach) else {
                continue;
            };
            if direct {
                let links = r.u8(self.key + FLAGS) & LINKS != 0;
                r.set_u8(self.key + FLASH, LINKS);
                r.set_u16(self.key + VELOCITY, if links { 0xffb0 } else { 0xfff0 });
                self.impact(host, actor);
            }
            // Only the first box candidate can claim links, even on a
            // radius miss. A rejected endpoint blocks all later ones.
            if first {
                while self.link(host, actor) {
                    self.impact(host, actor);
                }
                first = false;
            }
        }
        if first {
            for endpoint in self.endpoints() {
                r.set_u8(endpoint + 25, r.u8(endpoint + 25) & !PENDING);
            }
        }
    }

    fn tick(&self, host: &mut impl Host, elapsed: u32) -> bool {
        let r = self.r;
        let owner = Actor::at(r.u32(self.key + OWNER));
        if owner.is_some_and(|actor| actor.id(r) != r.u32(self.key + OWNER + 4)) {
            return false;
        }
        if r.u8(self.key + FLAGS) & ACTIVE == 0 {
            r.set_u16(self.key + RADIUS, 0);
            r.set_u16(self.key + VELOCITY, 0);
        } else {
            // Endpoints move at the new radius. Contact uses the old one.
            let reach = half(r, self.key + RADIUS);
            self.advance(host, owner.expect("active pulse owner"), reach, elapsed);
            self.drain(host);
            self.scan(host, reach);
        }
        true
    }
}

fn in_range(offset: Vec3, extent: i32, radius: i32) -> bool {
    let term = |x: i32, y| x.wrapping_mul(y) >> 12;
    let distance = offset
        .into_iter()
        .map(|x| x >> 4)
        .fold(0i32, |sum, x| sum.wrapping_add(term(x, x)));
    // Rounding the square of a combined radius changes edge contacts.
    let reach = term(radius, radius).wrapping_add(term(2 * radius + extent, extent));
    distance < reach
}

pub fn tick(r: Records<'_>, host: &mut impl Host, elapsed: u32) {
    delayed(r, host, elapsed);
    super::sweep(r);
    for slot in slots() {
        let key = r.u32(slot);
        if key != 0 && !(Pulse { r, key }).tick(host, elapsed) {
            host.release(r, r.u32(slot));
            r.set_u32(slot, 0);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn signed_endpoints_discard_fractional_bits_before_scaling() {
        for (axis, radius) in crate::geometry::scalar_samples() {
            let wide = i64::from(axis).div_euclid(16) * i64::from(radius);
            assert_eq!(endpoint_product(axis, radius), wide as i32);
        }
    }

    #[test]
    fn separate_rounding_at_the_boundary() {
        assert!(!in_range([3200 * 16, 0, 0], 200, 3001));
        assert!(in_range([3200 * 16 - 1, 0, 0], 200, 3001));
        let term = |x: i64, y: i64| ((x * y) as i32).div_euclid(4096);
        for (offset, extent) in [
            ([0, 0, 0], 0),
            ([1, -1, 15], 1),
            ([-16, 16, -17], -1),
            ([65535, -65535, 65536], 4096),
            ([i32::MIN, i32::MAX, 1], -32768),
            ([1048576, 741456, -741456], 32767),
        ] {
            let square = offset.map(|x| i64::from(x).div_euclid(16));
            let distance = square
                .into_iter()
                .fold(0i32, |sum, x| sum.wrapping_add(term(x, x)));
            for raw in i16::MIN..=i16::MAX {
                let r = i64::from(raw);
                let limit = term(r, r).wrapping_add(term(2 * r + extent, extent));
                assert_eq!(
                    in_range(offset, extent as i32, i32::from(raw)),
                    distance < limit
                );
            }
        }
    }

    struct Probe<'a> {
        r: Records<'a>,
        hits: Vec<u32>,
        released: u32,
    }

    impl Effects for Probe<'_> {
        fn impact(&mut self, _: Records<'_>, _: u32, actor: Actor, impact: Impact) {
            assert_eq!(impact.kind, 8);
            self.hits.push(actor.key());
            self.r.active().set_count(3);
        }
    }

    impl Host for Probe<'_> {
        fn draw(&mut self) -> u32 {
            unreachable!()
        }
        fn release(&mut self, _: Records<'_>, pulse: u32) {
            self.released = pulse;
        }
        fn repeat(&mut self, _: Actor, _: u32) {
            unreachable!()
        }
        fn fixed(&mut self, _: Records<'_>, _: Vec3, _: u16) -> u32 {
            unreachable!()
        }
        fn attached(&mut self, _: Records<'_>, _: Actor) -> u32 {
            unreachable!()
        }
        fn strand(&mut self, _: Records<'_>, _: u32, _: u32, _: Strand) {
            unreachable!()
        }
    }

    #[test]
    fn collision_uses_initial_radius_and_live_count() {
        fixture(0x4a0000, 0x80000, |r| {
            const PULSE: u32 = 0x4b0000;
            const SOURCE: u32 = PULSE + 512;
            let mut probe = Probe {
                r,
                hits: Vec::new(),
                released: 0,
            };
            r.set_u32(SLOTS, PULSE);
            r.set_u32(PULSE, PULSE + 0x900);
            r.set_u32(PULSE + OWNER, SOURCE);
            r.set_u32(PULSE + OWNER + 4, 17);
            r.set_u32(SOURCE + 8, 17);
            r.set_u8(SOURCE + 22, PLAYER);
            r.set_u8(SOURCE + 24, 1);
            r.set_u16(PULSE + RADIUS, 256);
            r.set_u16(PULSE + VELOCITY, 128);
            r.set_u16(PULSE + LIMIT, 512);
            r.set_u8(PULSE + FLAGS, ACTIVE);
            r.active().set_count(1);
            for (slot, x) in [0, 4096, 4095].into_iter().enumerate() {
                let actor = SOURCE + 256 * (slot as u32 + 1);
                r.active().set(slot as u32, Actor::at(actor));
                r.set_u32(actor + 8, actor);
                r.set_u32(actor + 92, x);
                r.set_u32(actor + 96, 4096);
            }
            tick(r, &mut probe, 0);
            assert_eq!(probe.hits, [SOURCE + 256, SOURCE + 768]);
            assert_eq!(r.u16(PULSE + RADIUS), 384);
            // Same actor number, different full identity.
            r.set_u32(SOURCE + 8, 0x10011);
            tick(r, &mut probe, 0);
            assert_eq!(probe.released, PULSE);
            assert_eq!(r.u32(SLOTS), 0);
        });
    }
}
