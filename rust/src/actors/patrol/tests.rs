use super::*;
use crate::records::fixture;
use core::cell::Cell;

const A: u32 = 0x10000;
const B: u32 = A + 512;
const OLD: u32 = A + 1024;

#[derive(Default)]
struct Capture<'a> {
    draws: Cell<u32>,
    clip: Cell<u32>,
    events: Cell<u32>,
    cadence: Cell<u32>,
    dispatch: Cell<u32>,
    ended: Cell<bool>,
    drive: Option<&'a dyn Fn()>,
}

impl crate::actors::aiming::Armed for Capture<'_> {
    fn draw(&self) -> u32 {
        self.draws.set(self.draws.get() + 1);
        9
    }
    fn select(&self, clip: u32, _: bool) {
        self.clip.set(clip);
    }
    fn step(&self, _: u32) -> u32 {
        self.events.get()
    }
    fn bounds(&self, _: i16) {}
    fn cadence(&self, _: u32, commit: bool) -> bool {
        assert!(!commit);
        self.cadence.set(self.cadence.get() + 1);
        false
    }
    fn fire(&self) {
        self.dispatch.set(self.dispatch.get() + 1);
    }
    fn impact(&self, _: u8, _: u8) {
        unreachable!()
    }
}

impl Events for Capture<'_> {
    fn drive(&self, _: u32) {
        self.drive.expect("unexpected drive")();
    }
    fn pose(&self) {
        unreachable!()
    }
    fn effect(&self, code: u8, direction: Option<Vec3>) {
        assert_eq!(code, 91);
        assert_eq!(direction, None);
    }
    fn end(&self) {
        self.ended.set(true);
    }
}

fn unit(r: Records<'_>) -> Patrol<'_, Capture<'_>> {
    Patrol {
        r,
        actor: Actor::at(A).unwrap(),
        host: Capture::default(),
    }
}

#[test]
fn zero_range_draws_once_and_lethal_overkill_finishes_at_the_threshold() {
    fixture(A, 1536, |r| {
        let unit = unit(r);
        r.set_u8(B + 73, 4);
        r.set_u16(A + GOAL, 0xffff);
        unit.initialize(|| B);
        assert_eq!(unit.groups(), 5);
        assert_eq!(unit.goal(), -1);
        assert_eq!(unit.host.draws.get(), 1);
        assert_eq!(r.u16(A + STOP_DISTANCE), 0);
        r.set_u16(A + MAX_HEALTH, 30);
        r.set_u16(A + HEALTH, (-120i16) as u16);
        unit.stop();
        assert!(unit.host.ended.get());
    });
}

#[test]
fn final_order_only_limits_the_horizontal_x_impulse() {
    let mut limits = crate::actors::active::Limits::default();
    limits.patrol(Order::Resume);
    assert_eq!(limits.horizontal(13), [Some(0), None]);
    limits.patrol(Order::Pursue);
    assert_eq!(limits.horizontal(13), [Some(1), None]);
}

#[test]
fn only_a_strictly_higher_low_nibble_wins_an_occupied_slot() {
    for a in 0..=u8::MAX {
        for b in 0..=u8::MAX {
            assert_eq!(higher_priority(a, b), a % 16 > b % 16);
        }
    }
    fixture(A, 1536, |r| {
        let unit = unit(r);
        let other = Actor::at(B).unwrap();
        assert!(!unit.accepts(other, TARGET));
        assert!(unit.accepts(other, SAVED));
        r.set_u32(A + TARGET, OLD);
        r.set_u32(A + SAVED, OLD);
        r.set_u8(B + KIND, 0xf3);
        r.set_u8(OLD + KIND, 3);
        assert!(!unit.accepts(other, TARGET));
        assert!(!unit.accepts(other, SAVED));
    });
}

#[test]
fn low_health_preserves_the_weapon_target_and_remembers_the_attacker() {
    fixture(A, 1536, |r| {
        let unit = unit(r);
        let other = Actor::at(B).unwrap();
        r.set_u8(B + 24, 1);
        r.set_u8(B + KIND, 1);
        r.set_u32(B + 8, 0x10007);
        r.set_u16(A + CHARGES, 1);
        for policy in 0..=u8::MAX {
            r.set_u8(A + OPTIONS, policy);
            let flags = (u32::from(policy) << 24) | 0x55aa23;
            for mode in [0, 1, 2, 3, 4, u8::MAX] {
                for health in [-1i16, 0, 4, 5] {
                    r.set_u16(A + HEALTH, health as u16);
                    r.set_u8(A + MODE, mode);
                    r.set_u32(A + FLAGS, flags);
                    r.set_u32(A + SAVED, OLD);
                    r.set_u32(A + TARGET, OLD);
                    unit.react(other);
                    let retreat = (0..5).contains(&health) && policy & 2 == 0 && mode != 4;
                    // The normal engage path still requires five health.
                    let engage =
                        !retreat && ((mode == 0 && health >= 5) || (mode == 1 && health >= 0));
                    assert_eq!(r.u32(A + TARGET), if engage { B } else { OLD });
                    assert_eq!(r.u32(A + SAVED), if retreat { B } else { OLD });
                    if retreat {
                        assert_eq!(r.u32(A + FLAGS), (flags & 0xf000_0000) | 0x0a55_aa23);
                        assert_eq!(r.u32(A + SAVED_ID), other.id(r));
                    }
                }
            }
        }
    });
}

#[test]
fn the_selected_death_variant_does_not_replace_the_request() {
    fixture(A, 512, |r| {
        let unit = unit(r);
        r.set_u32(A + 116, OLD);
        assert!(unit.request(58));
        assert_eq!(unit.host.clip.get(), 68);
        assert_eq!(r.u32(A + 116), 0);
        r.set_u32(A + 116, OLD);
        assert!(!unit.request(58));
        assert_eq!(r.u32(A + 116), OLD);
        assert_eq!(unit.host.draws.get(), 1);
    });
}

#[test]
fn next_attack_index_never_wraps_at_255() {
    for requested in 0..=255 {
        assert_eq!(keeps_action(requested, 40), matches!(requested, 40 | 41));
    }
    assert!(keeps_action(255, 254));
    assert!(!keeps_action(0, 255));
    fixture(A, 512, |r| {
        let unit = unit(r);
        for mode in 0..=u8::MAX {
            r.set_u8(A + MODE, mode);
            assert_eq!(unit.normal_cycle(), !(7..=8).contains(&mode));
        }
    });
}

#[test]
fn highest_pending_event_suppresses_every_lower_slot() {
    fixture(A, 512, |r| {
        r.set_u8(A + MODE, DYING);
        for event in [0, 1, 2, 3, 4, 63] {
            for lower in [0, 1, 2, 3, 63] {
                let unit = unit(r);
                unit.host.events.set((event << 7) | (lower << 1) | 1);
                assert_eq!(unit.tick(11), None);
                let last = if event == 0 { lower } else { event };
                assert_eq!(unit.host.cadence.get(), u32::from(last == 1));
                assert_eq!(unit.host.dispatch.get(), u32::from(last == 2));
                assert_eq!(unit.host.ended.get(), last == 3);
            }
        }
    });
}

#[test]
fn patrol_checks_the_weapon_target_after_driving() {
    fixture(A, 1536, |r| {
        let replace = || r.set_u32(B + fields::ID, 0x10007);
        let mut unit = unit(r);
        unit.host.drive = Some(&replace);
        r.set_u16(A + HEALTH, 10);
        r.set_u16(A + CHARGES, 1);
        r.set_u32(A + SAVED, OLD);
        r.set_u32(A + SAVED_ID, 11);
        r.set_u32(B + fields::CENTER, 512);
        for (key, saved, order) in [
            (B, 7, None),
            (B, 0x10007, Some(Order::Pursue)),
            (0, 0x10007, None),
        ] {
            r.set_u8(A + MODE, 0);
            r.set_u32(B + fields::ID, 7);
            r.set_u32(A + TARGET, key);
            r.set_u32(A + TARGET_ID, saved);
            assert_eq!(unit.travel(8), order);
            assert_eq!(r.u32(A + TARGET), key);
            assert_eq!(r.u32(A + TARGET_ID), saved);
            assert_eq!(r.u32(A + SAVED), OLD);
            assert_eq!(r.u32(A + SAVED_ID), 11);
        }
    });
}

#[test]
fn braking_uses_the_folded_gap_before_the_order_restores_speed() {
    fixture(A, 1024, |r| {
        let mut unit = unit(r);
        unit.host.drive = Some(&|| {});
        r.set_u16(A + HEALTH, 3);
        r.set_u8(A + OPTIONS, NO_RETREAT);
        r.set_u16(A + CHARGES, 1);
        r.set_u32(A + TARGET, B);
        r.set_u32(A + TARGET_ID, 9);
        r.set_u32(B + 8, 9);
        crate::contacts::store_vector(r, B + 92, [1024, 256, 4096]);
        r.set_u32(B + 104, 128);
        r.set_u32(A + SPEED, 34);
        r.set_u16(A + LIMIT, 39);
        // XY then Z gives 4351. Removing the radius leaves 4223, just
        // inside 264 * 16. The direct approximation would give 4288.
        for (limit, expected) in [(263, 34), (264, 39)] {
            r.set_u16(A + STOP_DISTANCE, limit);
            r.set_u16(A + DESIRED, 34);
            unit.travel(8);
            assert_eq!(r.u16(A + DESIRED), expected);
        }
    });
}
