use super::*;
use crate::geometry::distance2;
use crate::{actors::fields, records::fixture, targeting::search::Query};
use core::cell::Cell;

const PART: u32 = 0x500100;
const OWNER: u32 = 0x500300;
const MODEL: u32 = 0x500500;
const CONFIG: u32 = 0x500600;
const BOXES: u32 = 0x500700;

#[test]
fn shortest_arc_and_rate_keep_wrap_and_half_turn_direction() {
    fixture(0x500000, 65536, |r| {
        r.set_u32(PART + RATE, 7);
        for home in (0..4096).step_by(17) {
            for delta in -2047..=2048 {
                let target = (home + delta + 4096) % 4096;
                assert_eq!(distance(target, home), delta);
                assert_eq!(
                    limit(target, home),
                    (home + delta.clamp(-768, 768) + 4096) % 4096
                );
                r.set_u16(PART + YAW, home as u16);
                turn(r, PART, YAW, target, 3);
                assert_eq!(
                    signed(r, PART + YAW),
                    (home + delta.clamp(-21, 21) + 4096) % 4096
                );
            }
        }
        assert_eq!(limit(-1, 0), -1);
        for (rate, target, result) in [
            (u32::MAX, 8, 4094),
            (u32::MAX, -8, 2),
            (0x80000001, -8, 4094),
        ] {
            r.set_u16(PART + YAW, 0);
            r.set_u32(PART + RATE, rate);
            turn(r, PART, YAW, target, 2);
            assert_eq!(signed(r, PART + YAW), result);
        }
    });
}

#[test]
fn signed_pitch_and_axes_keep_separate_rounding() {
    assert_eq!(
        [1, -1, 511 << 12, 513 << 12, -513 << 12, i32::MIN].map(elevation),
        [-1, 0, -511, -512, 512, -512]
    );
    assert_eq!(
        [1, 2, 3, 9, 10].map(|speed| speed_pitch(11, speed)),
        [1024, 1024, 820, -409, 0]
    );
    assert_eq!(speed_pitch(0, 0), 1024);
    assert_eq!(speed_pitch(-9, -5), 0);
    assert_eq!(tilt(1, 1, 32768, 32768), (0, 0));
    assert_eq!(tilt(-1, 1, 32768, 32768), (-1, -1));
    assert_eq!(tilt(3, -27, 65536, 0), (27, 3));
    assert_eq!(distance2(-128, 64), 143);
    assert_eq!(distance2(-65, 128), 143);
    assert_eq!(distance2(i32::MIN, 3), 3 - (1 << 29) + (1 << 25));
}

#[test]
fn selector_or_negative_home_can_spin_even_while_held() {
    fixture(0x500000, 65536, |r| {
        let part = Actor::at(PART).unwrap();
        let owner = Actor::at(OWNER).unwrap();
        r.set_u32(PART + RATE, 4096);
        for (selector, home, flags, want) in [
            (0, 90, HOLD, 2048),
            (1, -1, HOLD, 2048),
            (1, 90, HOLD, 0),
            (1, 90, LIMITED, 90),
        ] {
            r.set_u16(PART + YAW, 0);
            r.set_u8(PART + SELECTOR, selector);
            r.set_u16(PART + HOME, home as u16);
            aim(r, part, owner, 1, flags, true);
            assert_eq!(signed(r, PART + YAW), want);
        }
    })
}

#[test]
fn mounted_aim_uses_the_full_target_id_without_changing_the_weapon() {
    fixture(0x480000, 0x90000, |r| {
        let (part, owner) = setup(r);
        let other = 0x500900;
        let weapon = PART + WEAPON;
        r.set_u32(other + fields::CENTER, 512);
        r.set_u8(PART + SELECTOR, 1);
        r.set_u16(PART + HOME, 90);
        r.set_u32(PART + RATE, 4096);
        for (key, saved, id, yaw) in [
            (other, 0x10007, 0x10007, 1024),
            (other, 0x10007, 7, 90),
            (other, 7, 8, 90),
            (0, 7, 7, 90),
            (other, 0, 0, 1024),
        ] {
            r.set_u32(other + fields::ID, id);
            r.set_u32(weapon + cadence::TARGET, key);
            r.set_u32(weapon + cadence::TARGET_ID, saved);
            aim(r, part, owner, 1, 0, true);
            assert_eq!(r.u16(PART + YAW), yaw);
            assert_eq!(r.u32(weapon + cadence::TARGET), key);
            assert_eq!(r.u32(weapon + cadence::TARGET_ID), saved);
        }
    });
}

#[test]
fn animation_consumes_each_six_bit_event_after_the_boundary() {
    fixture(0x500000, 65536, |r| {
        for event in 0..64 {
            for hold in [0, HOLD] {
                r.set_u16(PART + FLAGS, hold | STAGED);
                r.set_u8(PART + LATCH, PENDING);
                events(r, PART, 1 | event << 1);
                assert_eq!(r.u8(PART + LATCH) == READY, matches!(event, 1 | 2));
                assert_eq!(
                    r.u16(PART + FLAGS),
                    STAGED
                        | match event {
                            2 => HOLD,
                            3 => 0,
                            _ => hold,
                        }
                );
            }
        }
        r.set_u8(PART + LATCH, PENDING);
        events(r, PART, (2 << 1) | (3 << 7));
        assert_eq!(r.u8(PART + LATCH), READY);
        assert_eq!(r.u16(PART + FLAGS), STAGED);
    });
}

#[derive(Default)]
struct Host {
    packet: Cell<u32>,
    shot: Cell<Option<(u32, u32, u8)>>,
    stages: Cell<u32>,
}

impl cadence::Events for Host {
    fn compacting(&self, _: Actor, _: u32) {
        unreachable!()
    }
    fn draw(&self) -> u32 {
        unreachable!()
    }
    fn announce(&self, _: Records<'_>, _: u32, _: bool, _: u32, _: Actor) {
        unreachable!()
    }
    fn retained(&self, _: Records<'_>, _: Actor, _: Actor, _: u32, _: u32) -> bool {
        unreachable!()
    }
    fn find(&self, _: Records<'_>, _: Actor, _: Query) -> Option<Actor> {
        unreachable!()
    }
    fn fire(&self, r: Records<'_>, weapon: u32, actor: Actor, owner: u32, commit: u8) -> u8 {
        assert_eq!(weapon, PART + WEAPON);
        if owner != 0 {
            assert_eq!(r.u8(PART + LATCH), IDLE);
        }
        assert!(
            self.shot
                .replace(Some((actor.key(), owner, commit)))
                .is_none()
        );
        r.set_u16(PART + FLAGS, r.u16(PART + FLAGS) ^ STAGED);
        1
    }
}

impl Events for Host {
    fn step(&self, r: Records<'_>, part: Actor, _: u32) -> u32 {
        assert_eq!(part.shape().center(r), [0, 48, 0]);
        r.set_u16(PART + FRAME, u16::MAX);
        self.packet.get()
    }
    fn bounds(&self, r: Records<'_>, part: Actor, frame: i16) {
        assert_eq!(frame, -1);
        if self.packet.get() == 4 {
            assert_eq!(r.u8(part.key() + LATCH), READY);
            assert_ne!(r.u16(PART + FLAGS) & HOLD, 0);
        }
    }
    fn stage(&self, r: Records<'_>, part: Actor) {
        assert_eq!(r.u8(part.key() + LATCH), PENDING);
        self.stages.set(self.stages.get() + 1);
    }
}

fn setup(r: Records<'_>) -> (Actor, Actor) {
    r.set_u32(OWNER + 8, 1);
    r.set_u32(OWNER + OWNER_FLAGS, WORLD);
    r.set_u32(PART + PARENT, OWNER);
    r.set_u32(PART + 40, MODEL);
    r.set_u32(MODEL + 16, 1);
    r.set_u32(MODEL + 52, BOXES);
    r.set_u16(BOXES + 10, 3);
    r.active().set_limit(10);
    r.set_u32(PART + WEAPON, CONFIG);
    r.set_u8(CONFIG + 1, 1);
    r.set_u16(PART + WEAPON + 32, 1);
    r.set_u8(PART + WEAPON + 34, 1);
    (Actor::at(PART).unwrap(), Actor::at(OWNER).unwrap())
}

#[test]
fn live_staging_change_then_commit_on_the_same_event_as_a_hold() {
    fixture(0x500000, 65536, |r| {
        let (part, _) = setup(r);
        let host = Host::default();
        r.set_u16(PART + FLAGS, FIXED);
        update(r, part, 1, &host);
        assert_eq!(host.shot.take(), Some((PART, OWNER, 1)));
        assert_eq!(host.stages.get(), 1);
        assert_eq!(r.u8(PART + LATCH), PENDING);
        host.packet.set(4);
        update(r, part, 1, &host);
        assert_eq!(host.shot.take(), Some((PART, OWNER, 1)));
        assert_eq!(r.u8(PART + LATCH), IDLE);
        assert_eq!(r.u16(PART + FLAGS), FIXED | HOLD);
        host.packet.set(0);
        update(r, part, 1, &host);
        assert_eq!(host.shot.take(), None);
    });
}

#[test]
fn disabled_and_owner_weapons_take_priority_over_part_latches() {
    fixture(0x500000, 65536, |r| {
        let (part, owner) = setup(r);
        let host = Host::default();
        for flags in 0..=u16::MAX {
            r.set_u16(PART + FLAGS, flags);
            r.set_u8(PART + LATCH, IDLE);
            fire(r, &host, part, owner, 1);
            let want = if flags & 4 != 0 {
                None
            } else if flags & 8 != 0 {
                Some((OWNER, 0, 1))
            } else if flags & 0x8000 != 0 {
                None
            } else {
                Some((PART, OWNER, u8::from(flags & 128 == 0)))
            };
            assert_eq!(host.shot.take(), want);
        }
    })
}
