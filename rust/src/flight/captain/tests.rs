use super::*;
use crate::{
    actors::HEAD,
    flight::{
        BANK, FALLING, WAIT_RESET,
        tests::{Event::*, MISSION, PICKUP, PLANE, PLAYER, STATE_KEY, with_plane},
    },
};

#[test]
fn signed_thresholds_and_predecision_reload_span_all_levels() {
    for value in i16::MIN..=i16::MAX {
        let half = (i32::from(value) - i32::from(value < 0)) / 2;
        for mode in 0..4 {
            let expected = if mode == 1 || mode == 2 {
                half as i16
            } else {
                value
            };
            assert_eq!(threshold_for(mode, value), expected);
        }
    }
    for level in 0..10 {
        let base = 848 - 80 * level;
        for mode in 0..4 {
            for word in 0..512 {
                let expected = if mode == 2 {
                    base - word % 32
                } else {
                    base + word % 256
                };
                assert_eq!(cooldown(level, mode, word), expected as u16);
            }
        }
    }
    assert_eq!(cooldown(7, PATROL, 35), 323);
    assert_eq!(cooldown(7, DEFEND, 35), 285);
}

#[test]
fn only_first_return_boosts_speed_and_only_redirects_pause_the_clock() {
    with_plane(|plane, world| {
        let r = plane.r;
        r.set_u32(STATE_KEY + HOME, 0x4000);
        r.set_u16(STATE_KEY + THRESHOLD, 50);
        r.set_u16(STATE_KEY + COUNTDOWN, 96);
        r.set_u16(PLANE + 28, 1);
        for level in 0..10 {
            r.set_u32(MISSION + LEVEL, level);
            r.set_u8(PLANE + MOVEMENT, NORMAL);
            r.set_u32(PLANE + SPEED, 65536);
            plane.update_captain(world, 8);
            let expected = match level {
                0..=3 => 69632,
                4..=7 => 73728,
                _ => 81920,
            };
            assert_eq!(plane.word(SPEED), expected);
            assert_eq!(plane.movement(), RETURNING);
            plane.update_captain(world, 8);
            assert_eq!(plane.word(SPEED), expected);
            assert_eq!(r.u16(STATE_KEY + COUNTDOWN), 96);
        }
        assert_eq!(world.count.get(), 0);
    });
}

#[test]
fn recovery_breaks_ties_in_roster_order_and_checks_steering_before_redirecting() {
    with_plane(|plane, world| {
        use Recovery::*;
        let r = plane.r;
        r.set_u8(PLANE + MOVEMENT, RETURNING);
        r.set_u16(STATE_KEY + SAVED_STEERING, 13);
        r.set_u32(HEAD, PICKUP);
        for item in [PICKUP, PICKUP + 512] {
            r.set_u32(item + 8, item + 1);
            r.set_u8(item + 22, 16);
            r.set_u32(item + pickups::PAYLOAD, pickups::HEALTH | pickups::ONCE);
        }
        r.set_u32(PICKUP, PICKUP + 512);
        for (home, gap, action, steer) in [
            (54000, 0, Heal, 52),
            (54000, 4095, Heal, 52),
            (54000, 4096, Redirect, 52),
            (54000, 53999, Redirect, 52),
            (54000, 54000, Continue, 52),
            (54000, 54001, Continue, 52),
            (54000, 81920, Continue, 13),
            (90000, 81919, Redirect, 52),
            (90000, 81920, Redirect, 13),
        ] {
            r.set_u32(STATE_KEY + HOME, home);
            r.set_u32(PICKUP + POSITION, gap);
            r.set_u32(PICKUP + 512 + POSITION, 0u32.wrapping_sub(gap));
            r.set_u16(PLANE + STEERING, 13);
            r.set_u32(PLANE + GOAL, 17);
            assert_eq!(plane.recover(world), action);
            assert_eq!(r.u16(PLANE + STEERING), steer);
            assert_eq!(
                r.u32(PLANE + GOAL),
                if action == Redirect { gap } else { 17 }
            );
        }
        assert_eq!(
            world.events.borrow().as_slice(),
            [Retire(PICKUP), Retire(PICKUP)]
        );
        r.set_u32(PICKUP + 8, 0);
        r.set_u32(PICKUP + 512 + pickups::PAYLOAD, 0);
        assert_eq!(plane.recover(world), Redirect);
        assert_eq!(r.u32(PLANE + GOAL), 90000);
    });
}

#[test]
fn healing_publishes_incoming_health_and_runs_both_guns_before_shared_flight() {
    with_plane(|plane, world| {
        let r = plane.r;
        r.set_u16(PLANE + 28, 1);
        r.set_u32(STATE_KEY + HOME, 83);
        r.set_u32(STATE_KEY + HOME + 8, 16341);
        r.set_u16(STATE_KEY + THRESHOLD, 5);
        r.set_u16(STATE_KEY + COUNTDOWN, 1000);
        r.set_u16(STATE_KEY + SAVED_STEERING, 7);
        plane.update_captain(world, 0);
        assert_eq!(r.u32(STATE_KEY + METER + 4), 1);
        assert_eq!(plane.actor.health(r), 400);
        assert_eq!(r.u16(STATE_KEY + COUNTDOWN), 0);
        assert_eq!(r.u16(PLANE + STEERING), 7);
        assert_eq!(r.u32(MISSION + 224), 4);
        assert_eq!(
            world.events.borrow().as_slice(),
            [Service(STATE_KEY + 80, 0), Service(STATE_KEY + 120, 0)]
        );
        assert_eq!(world.count.get(), 1);
    });
}

#[test]
fn landing_credits_player_one_before_the_retirement_script_and_resets_on_zero() {
    with_plane(|plane, world| {
        let r = plane.r;
        r.set_u32(PLANE + 140, 0x80000007);
        r.set_u32(PLANE + 152, 0xabc);
        r.set_u8(PLANE + 25, 0xf7);
        r.set_u8(PLANE + MOVEMENT, FALLING);
        r.set_u32(MISSION + LEVEL, 9);
        r.set_u16(STATE_KEY + 62, u16::MAX);
        r.set_u8(STATE_KEY + SAVED_MOVEMENT, RETURNING);
        plane.store(ORIGIN, [1, 2, 3]);
        plane.store(BANK, [4, 5, 6]);
        plane.update(world, 8);
        assert_eq!(plane.movement(), WAIT_RESET);
        assert_eq!(plane.actor.health(r), -1);
        assert_eq!(r.u16(PLANE + MOVEMENT_TIMER), 750);
        assert_eq!(r.u32(STATE_KEY + 72), 123);
        assert_eq!(r.u16(STATE_KEY + 62), 0);
        assert_eq!(r.u16(PLAYER + 512 + 20), 1);
        assert_eq!(
            world.events.borrow().as_slice(),
            [Impact(0, 30), Script(0xabc)]
        );
        r.set_u16(DELTA, 375);
        plane.wait_for_restart(world);
        assert_eq!(world.count.get(), 0);
        plane.wait_for_restart(world);
        assert_eq!(world.count.get(), 2);
        assert_eq!(plane.actor.health(r), 400);
        assert_eq!(r.u8(PLANE + 25), 7);
        assert_eq!(plane.movement(), RETURNING);
        assert_eq!(plane.point(POSITION), [1, 2, 3]);
        assert_eq!(plane.point(BANK), [0; 3]);
        assert_eq!(r.u32(MISSION + 224), 9);
        plane.mark_source(0x10057);
        assert_eq!(r.u32(MISSION + 224), 9);
        plane.mark_source(87);
        assert_eq!(r.u32(MISSION + 224), 5);
    });
}
