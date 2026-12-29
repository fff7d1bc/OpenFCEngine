//! A blast snapshots its source and roster length. Every recipient can
//! change the live origin, later slots and even the enclosing spatial gates.
use super::{Packet, REJECT};
use crate::actors::fields;
use crate::actors::{
    Actor,
    active::{Extent, participants},
};
use crate::geometry::{Vec3, product};
use crate::records::Records;

const INNER: u32 = 0x4a13e8;
const CONE: u32 = 0x4a13ec;
const PLANES: u32 = 0x4a13f0;
const CONE_X: u32 = 0x4a13c0;
const CONE_Z: u32 = 0x4a13c4;
const THRESHOLD: u32 = 0x4a13cc;
const EXCLUDE: u32 = 0x20_0000;

pub enum Pattern {
    Circle,
    Ring {
        inner: u32,
        planes: u8,
    },
    Cone {
        inner: u32,
        direction: Vec3,
        threshold: i32,
    },
}

// The multiplier retains the signed 16.16 product. Even a negative
// radius takes the signed shift before unsigned reciprocal division.
fn falloff(power: u32, radius: i32) -> i32 {
    let fixed = (power << 16) as i32;
    let half = (radius.wrapping_abs() >> 1) as u32;
    let inverse = 0x8000_0000u32 / half.max(1);
    let factor = product(fixed.wrapping_abs(), inverse as i32);
    if (fixed > 0) == (radius > 0) {
        factor
    } else {
        factor.wrapping_neg()
    }
}

fn projection(delta: i32, distance: i32, coefficient: i16) -> i32 {
    let divisor = distance >> 8;
    let scaled = delta << 4;
    let value = if divisor == 0 {
        scaled
    } else {
        scaled.wrapping_div(divisor)
    };
    value.wrapping_mul(i32::from(coefficient)) >> 12
}

fn between_planes(r: Records<'_>, actor: Actor, y: i32) -> bool {
    let planes = r.u8(PLANES);
    if planes & 1 == 0 {
        return true;
    }
    let shape = actor.shape();
    let radius = shape.volume_radius(r).wrapping_add(4096);
    let center = shape.center(r)[1];
    center.wrapping_add(radius) >= y && (planes & 2 != 0 || center.wrapping_sub(radius) <= y)
}

// The major axis plus half the smaller axis, rounded up. Use the sign
// of the wrapping difference to select the smaller component.
fn ground(x: i32, z: i32) -> i32 {
    let x = x.wrapping_abs();
    let z = z.wrapping_abs();
    let minor = if x.wrapping_sub(z) < 0 { x } else { z };
    x.wrapping_add(z).wrapping_sub(minor >> 1)
}

fn in_range(r: Records<'_>, actor: Actor, origin: Vec3, radius: i32) -> Option<i32> {
    let x = (r.u32(actor.key() + fields::POSITION) as i32).wrapping_sub(origin[0]);
    let z = (r.u32(actor.key() + fields::Z) as i32).wrapping_sub(origin[2]);
    let distance = ground(x, z);
    if distance >= radius || distance < r.u32(INNER) as i32 || !between_planes(r, actor, origin[1])
    {
        return None;
    }
    if r.u8(CONE) != 0 {
        let sum = projection(z, distance, r.u16(CONE_Z) as i16).wrapping_add(projection(
            x,
            distance,
            r.u16(CONE_X) as i16,
        ));
        if sum < i32::from(r.u16(THRESHOLD) as i16) {
            return None;
        }
    }
    Some(distance)
}

pub struct Blast {
    pub power: u32,
    pub radius: i32,
    pub source: Option<Actor>,
    pub pattern: Pattern,
}

impl Blast {
    pub fn send(
        self,
        r: Records<'_>,
        origin: impl Fn() -> Vec3,
        mut deliver: impl FnMut(Actor, u32, &Packet),
    ) {
        match self.pattern {
            Pattern::Circle => {}
            Pattern::Ring { inner, planes } => {
                r.set_u32(INNER, inner);
                r.set_u8(PLANES, planes | 1);
            }
            Pattern::Cone {
                inner,
                direction,
                threshold,
            } => {
                r.set_u16(CONE_X, (direction[0] >> 4) as u16);
                r.set_u16(CONE_Z, (direction[2] >> 4) as u16);
                r.set_u16(THRESHOLD, (threshold >> 4) as u16);
                r.set_u32(INNER, inner);
                r.set_u8(CONE, 1);
            }
        }
        let multiplier = falloff(self.power, self.radius);
        let mut packet = Packet {
            source: self.source.map_or(0, Actor::key),
            id: self.source.map_or(0, |source| u32::from(source.number(r))),
            flags: u8::from(r.u32(INNER) as i32 > 0),
            amount: 0,
        };
        for actor in participants(r, Extent::Initial) {
            if actor.flags(r) & (EXCLUDE | REJECT) != 0 {
                continue;
            }
            if let Some(distance) = in_range(r, actor, origin(), self.radius) {
                packet.amount =
                    (product(multiplier, self.radius.wrapping_sub(distance)) >> 16) as u16;
                if packet.amount != 0 {
                    deliver(actor, actor.handler(r), &packet);
                }
            }
        }
        // A nested blast clears the gate. Restoring an outer value would
        // change its later recipients, including those in the same frame.
        match self.pattern {
            Pattern::Circle => {}
            Pattern::Ring { .. } => {
                r.set_u8(PLANES, 0);
                r.set_u32(INNER, 0);
            }
            Pattern::Cone { .. } => {
                r.set_u8(CONE, 0);
                r.set_u32(INNER, 0);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn fixed_point_rounding_and_projection() {
        let exact = falloff(50, 2048);
        assert_eq!(exact, 104857600);
        assert_eq!(product(exact, 2048), 50 << 16);
        let ring = falloff(50, 13088);
        assert_eq!(ring, 16408000);
        assert_eq!(product(ring, 13088) >> 16, 49);
        assert_eq!(falloff(50, -13088), -ring);
        assert_eq!(falloff(-50i32 as u32, -13088), ring);
        assert_eq!(projection(8192, 8192, 4096), 4096);
        assert_eq!(projection(8192, 8192, -4096), -4096);
        assert_eq!(projection(1, 1, 4096), 16);
        assert_eq!(ground(5, -3), 7);
    }

    #[test]
    fn nested_blast_keeps_the_packet_filter_but_clears_the_outer_gates() {
        use crate::records::fixture;
        fixture(0x4a0000, 0x80000, |r| {
            let [source, a, b, c] = [0x4b0000u32, 0x4b1000, 0x4b2000, 0x4b3000];
            for key in [a, b, c] {
                r.set_u32(key + 8, key);
            }
            r.set_u16(source + 20, 0xc025);
            r.active().set_count(2);
            r.active().set(0, Actor::at(a));
            r.active().set(1, Actor::at(b));
            r.set_u32(a + 80, 65536);
            r.set_u32(c + 96, 8192);
            let blast = |pattern| Blast {
                power: 12,
                radius: 262144,
                source: Actor::at(source),
                pattern,
            };
            let mut observed = Vec::new();
            blast(Pattern::Ring {
                inner: 65536,
                planes: 0,
            })
            .send(
                r,
                || [0; 3],
                |actor, _, packet| {
                    observed.push((actor.key(), packet.amount, packet.flags, packet.id));
                    if actor.key() == a {
                        r.active().set_count(0);
                        r.active().set(1, Actor::at(c));
                        r.set_u16(source + 20, 42);
                        blast(Pattern::Ring {
                            inner: 1,
                            planes: 0,
                        })
                        .send(r, || [0; 3], |_, _, _| unreachable!());
                    }
                },
            );
            assert_eq!(observed, [(a, 9, 1, 0xc025), (c, 12, 1, 0xc025)]);
            r.active().set_count(1);
            let cone = Pattern::Cone {
                inner: 0,
                direction: [-65536, 0, 0],
                threshold: 32768,
            };
            blast(cone).send(r, || [0; 3], |_, _, _| unreachable!());
            blast(Pattern::Circle).send(
                r,
                || [0; 3],
                |actor, _, packet| {
                    observed.push((actor.key(), packet.amount, packet.flags, packet.id));
                },
            );
            assert_eq!(observed[2], (a, 9, 0, 42));
        });
    }
}
