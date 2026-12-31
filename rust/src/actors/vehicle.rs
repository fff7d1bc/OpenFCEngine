//! Animated vehicles can exchange speed and forward a contact to the
//! leading vehicle. The original recipient still owns the fall decision.
use super::{Actor, class};
use crate::actors::fields::{DIRECTION, HEALTH, SPEED};
use crate::{
    contacts::{HEIGHT, vector},
    geometry::{dot, folded_length, product},
    records::Records,
};
use core::array::from_fn;

pub mod animated;
pub mod motion;
pub mod route;

use crate::actors::fields::NEAREST as CONTACT;
use crate::actors::fields::NEAREST_GAP as SEPARATION;
const CADENCE_HIGH: u32 = 165;
const FALL_RATE: u32 = 170;
const FALL_SPEED: u32 = 172;
const FALL_PITCH: u32 = 176;
const FALL_ROLL: u32 = 180;
pub const ROUTE: u32 = 220;
const TERMINAL: u32 = 346;

const PROGRESS: u32 = 28;
const LENGTH: u32 = 32;
const ALTITUDE: u32 = 38;
const LIMIT: u32 = 48;
const TARGET_SPEED: u32 = 50;
const FLAGS: u32 = 60;
const TIMER: u32 = 64;
const CURRENT: u32 = 68;
const NEXT: u32 = 70;
const PREVIOUS: u32 = 72;
const YAW: u32 = 78;
const PITCH: u32 = 84;
const BANK: u32 = 90;

const STOP: u32 = 64;
const CAN_FALL: u32 = 0x2000;
const FALLING: u32 = 0x4000_0000;
const PHASE: u32 = 0xc000_0000;
const VEHICLE: u32 = 0x8000_0000;

fn half(r: Records<'_>, key: u32) -> i32 {
    i32::from(r.u16(key) as i16)
}

fn remaining(r: Records<'_>, route: u32) -> i32 {
    (half(r, route + LENGTH) << 8).wrapping_sub(r.u32(route + PROGRESS) as i32)
}

fn exchange(r: Records<'_>, actor: Actor, other: Actor) -> Actor {
    let route = actor.key() + ROUTE;
    let peer = other.key() + ROUTE;
    let current = r.u16(route + CURRENT);
    let swap = if r.u16(peer + CURRENT) == current {
        remaining(r, peer) < remaining(r, route)
    } else {
        r.u16(peer + PREVIOUS) == current
    };
    let (front, back) = if swap { (other, actor) } else { (actor, other) };
    let ahead = front.key() + ROUTE;
    let behind = back.key() + ROUTE;
    let rear = r.u16(behind + CURRENT);
    if rear != r.u16(ahead + CURRENT) && rear != r.u16(ahead + PREVIOUS) {
        return front;
    }

    let impulse = r.u32(back.key() + SPEED) as i32;
    let speed = (r.u32(front.key() + SPEED) as i32).wrapping_add(impulse >> 1);
    r.set_u32(front.key() + SPEED, speed as u32);
    let limit = half(r, ahead + LIMIT) << 1;
    if speed > limit {
        r.set_u32(front.key() + SPEED, limit as u32);
    }
    r.set_u16(ahead + TIMER, (-300i16) as u16);
    // Self-contact halves the newly clamped speed, then replaces the timer.
    let speed = r.u32(back.key() + SPEED) as i32;
    r.set_u32(back.key() + SPEED, (speed >> 1) as u32);
    r.set_u16(behind + TIMER, 300);
    front
}

/// Patrol vehicles share the speed exchange but keep their own reaction
/// after it. The source remains the other actor even when it also leads.
pub fn encounter(r: Records<'_>, actor: Actor, other: Actor) -> Option<Actor> {
    let key = actor.key() + ROUTE + FLAGS;
    let flags = r.u32(key);
    if flags & PHASE == FALLING {
        r.set_u16(actor.key() + HEALTH, u16::MAX);
        r.set_u32(key, flags | PHASE);
    }
    if flags & 8 == 0 && other.flags(r) & VEHICLE != 0 {
        let front = if flags & STOP == 0 && half(r, other.key() + ROUTE + TIMER) >= 0 {
            exchange(r, actor, other)
        } else {
            actor
        };
        return (flags & 128 != 0).then_some(front);
    }
    Some(actor)
}

fn roll_rate(bank: i16, draw: u32) -> i16 {
    let step = (draw & 3) as i16 + 1;
    if bank > 2048 || bank == 0 && step & 1 != 0 {
        -step
    } else {
        step
    }
}

pub fn hit(r: Records<'_>, actor: Actor, deliver: impl FnOnce(), mut draw: impl FnMut() -> u32) {
    // Carriers and squads keep a part pointer at the terminal state offset.
    let key = actor.key();
    if actor.class(r) == class::ANIMATED && r.u8(key + TERMINAL) == 1 {
        return;
    }
    deliver();

    let route = key + ROUTE;
    let flags = r.u32(route + FLAGS);
    if flags & CAN_FALL == 0 || actor.health(r) >= 0 || half(r, route + ALTITUDE) <= 0 {
        return;
    }
    match flags & PHASE {
        FALLING => r.set_u16(key + HEALTH, 0),
        0 if draw() & 15 < 12 => {
            let flags = r.u32(route + FLAGS);
            r.set_u8(key + CADENCE_HIGH, r.u8(key + CADENCE_HIGH) | 1);
            let pitch = half(r, route + PITCH);
            r.set_u32(key + FALL_SPEED, 0);
            r.set_u32(route + FLAGS, flags | FALLING);
            let bank = r.u16(route + BANK);
            r.set_u32(key + FALL_PITCH, pitch as u32);
            r.set_u16(key + FALL_ROLL, bank);
            // The first roll is visible when the second draw runs.
            let step = draw();
            let rate = roll_rate(r.u16(route + BANK) as i16, step);
            r.set_u16(key + FALL_RATE, rate as u16);
            r.set_u32(route + FLAGS, r.u32(route + FLAGS) & !5);
            r.set_u16(key + HEALTH, 0);
        }
        _ => {}
    }
}

fn follow_vehicle(r: Records<'_>, route: u32, other: Actor) {
    let peer = other.key() + ROUTE;
    if r.u32(peer) == r.u32(route) {
        let next = r.u16(peer + CURRENT);
        let current = r.u16(route + CURRENT);
        if next == current {
            if remaining(r, peer) >= remaining(r, route) {
                return;
            }
        } else if current != r.u16(peer + PREVIOUS) && r.u16(route + NEXT) != next {
            r.set_u16(route + TIMER, 1);
            return;
        }
    }
    // Clamp only after narrowing the half-speed to a signed halfword.
    let speed = ((r.u32(other.key() + SPEED) as i32) >> 1) as i16;
    let limit = r.u16(route + LIMIT) as i16;
    r.set_u16(route + TARGET_SPEED, speed as u16);
    if speed > limit {
        r.set_u16(route + TARGET_SPEED, limit as u16);
    }
    r.set_u16(route + TIMER, 300);
    if half(r, peer + TIMER) > 0 {
        r.set_u16(peer + TIMER, 1);
    }
}

fn alignment(projection: i32, length: i32) -> i32 {
    if length < 16 {
        return 65536;
    }
    let factor = (0x8000_0000u32 / (length as u32 >> 1)) as i32;
    let magnitude = product(factor, projection.wrapping_abs());
    if projection > 0 {
        magnitude
    } else {
        magnitude.wrapping_neg()
    }
}

pub fn follow(r: Records<'_>, actor: Actor) {
    let key = actor.key();
    let route = key + ROUTE;
    let separation = half(r, key + SEPARATION);
    let flags = r.u32(route + FLAGS);
    if separation >= 0x4000 || flags & (STOP | 8) != 0 || flags & PHASE == FALLING {
        return;
    }
    let other = Actor::at(r.u32(key + CONTACT)).expect("nearest vehicle contact");
    let a = actor.shape().center(r);
    let b = other.shape().center(r);
    let offset = from_fn(|i| b[i].wrapping_sub(a[i]));
    let height = |actor: Actor| half(r, actor.shape().key() + HEIGHT) << 4;
    let rise = offset[1]
        .wrapping_abs()
        .wrapping_add(height(actor))
        .wrapping_sub(height(other));
    if rise > 0x1400 {
        return;
    }
    let facing = dot(vector(r, key + DIRECTION), offset);
    let length = folded_length(offset);
    let alignment = alignment(facing, length);
    if alignment <= 0xf600 && (separation >= 0x2000 || alignment <= 0x8000) {
        return;
    }

    if other.flags(r) & VEHICLE != 0 {
        follow_vehicle(r, route, other);
    } else if alignment >= 0xf600 && length < 0x4000 {
        if actor.class(r) == 26 {
            let speed = half(r, route + LIMIT) >> 2;
            r.set_u16(route + TIMER, 300);
            r.set_u16(route + TARGET_SPEED, speed as u16);
        } else {
            r.set_u16(route + TARGET_SPEED, 0);
            r.set_u16(route + TIMER, 300);
        }
    } else {
        let speed = (r.u32(key + SPEED) as i32 >> 1) + (half(r, route + LIMIT) >> 2);
        r.set_u16(route + TIMER, 300);
        r.set_u16(route + TARGET_SPEED, speed as u16);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    const CAR: u32 = 0x10000;
    const PEER: u32 = CAR + 512;

    #[test]
    fn all_bank_angles_and_both_random_decisions() {
        for bank in i16::MIN..=i16::MAX {
            for step in 1..=4 {
                let reverse = bank > 2048 || bank == 0 && (step == 1 || step == 3);
                let draw = 0xffff_fffc | (step - 1) as u32;
                assert_eq!(roll_rate(bank, draw), if reverse { -step } else { step });
            }
        }
        fixture(CAR, 512, |r| {
            let actor = Actor::at(CAR).unwrap();
            let route = CAR + ROUTE;
            for phase in 0..4 {
                for choice in 0..16 {
                    let mut draws = 0;
                    r.set_u32(route + FLAGS, (phase << 30) | CAN_FALL | 5);
                    r.set_u16(route + ALTITUDE, 1);
                    r.set_u16(route + PITCH, (-7i16) as u16);
                    r.set_u16(route + BANK, 2048);
                    hit(
                        r,
                        actor,
                        || r.set_u16(CAR + HEALTH, u16::MAX),
                        || {
                            draws += 1;
                            if draws == 1 {
                                return 0xffff_fff0 | choice;
                            }
                            assert_eq!(r.u16(CAR + FALL_ROLL), 2048);
                            assert_eq!(r.u32(CAR + FALL_PITCH) as i32, -7);
                            r.set_u16(route + BANK, 2049);
                            3
                        },
                    );
                    let fell = phase == 0 && choice < 12;
                    assert_eq!(draws, u32::from(phase == 0) + u32::from(fell));
                    assert_eq!(actor.health(r), if fell || phase == 1 { 0 } else { -1 });
                    if fell {
                        assert_eq!(r.u16(CAR + FALL_RATE) as i16, -4);
                        assert_eq!(r.u32(route + FLAGS), CAN_FALL | FALLING);
                    }
                }
            }
        });
    }

    #[test]
    fn self_contact_halves_the_clamped_speed() {
        fixture(CAR, 512, |r| {
            let actor = Actor::at(CAR).unwrap();
            r.set_u32(CAR + 36, VEHICLE);
            r.set_u32(CAR + SPEED, 250);
            r.set_u16(CAR + ROUTE + LIMIT, 100);
            assert!(encounter(r, actor, actor).is_none());
            assert_eq!(r.u32(CAR + SPEED), 100);
            assert_eq!(r.u16(CAR + ROUTE + TIMER), 300);
        });
    }

    #[test]
    fn nearest_peer_uses_the_narrowed_target_and_shortens_a_positive_timer() {
        fixture(CAR, 1024, |r| {
            let actor = Actor::at(CAR).unwrap();
            r.set_u32(CAR + CONTACT, PEER);
            r.set_u32(PEER + 36, VEHICLE);
            r.set_u32(PEER + SPEED, 65536);
            r.set_u16(PEER + ROUTE + TIMER, 10);
            r.set_u32(PEER + ROUTE + PROGRESS, 1);
            follow(r, actor);
            assert_eq!(r.u16(CAR + ROUTE + TARGET_SPEED), 0x8000);
            assert_eq!(r.u16(CAR + ROUTE + TIMER), 300);
            assert_eq!(r.u16(PEER + ROUTE + TIMER), 1);
            r.set_u16(PEER + ROUTE + CURRENT, 4);
            r.set_u16(PEER + ROUTE + PREVIOUS, 5);
            follow(r, actor);
            assert_eq!(r.u16(CAR + ROUTE + TIMER), 1);
            assert_eq!(r.u16(CAR + ROUTE + TARGET_SPEED), 0x8000);
        });
    }
}
