use super::*;
use crate::flight::tests::{Event::Setup, MISSION, PLANE, SOURCE, STATE_KEY, with_plane};

#[test]
fn signed_speed_truncates_but_negative_intervals_round_down() {
    with_plane(|plane, _| {
        let r = plane.r;
        for value in i16::MIN..=i16::MAX {
            r.set_u16(SOURCE + 70, value as u16);
            r.set_u16(SOURCE + 76, value as u16);
            plane.properties(SOURCE);
            let scaled = i32::from(value) * 300;
            let interval = (scaled - if scaled < 0 { 255 } else { 0 }) / 256;
            assert_eq!(r.u16(PLANE + MOVEMENT_TIMER), interval as u16);
            assert_eq!(plane.word(SPEED), i32::from(value) * 4096 / 300);
        }
    });
    for span in -65535..=65535 {
        let expected = if span > 0 {
            0x10000000 / span as u32
        } else {
            0
        };
        assert_eq!(reciprocal(span), expected);
    }
}

#[test]
fn spawn_options_do_not_change_the_saved_home() {
    with_plane(|plane, world| {
        let r = plane.r;
        r.set_u8(PLANE + 22, 9);
        r.set_u16(PLANE + 108, 2);
        r.set_u16(SOURCE + 64, 32);
        r.set_u16(SOURCE + 74, 256);
        r.set_u16(SOURCE + 80, 7);
        r.set_u16(SOURCE + 82, (-9i16) as u16);
        world.floor.set(100);
        world.draw.set(1025);
        for options in 0..=u8::MAX {
            r.set_u8(SOURCE + 57, options);
            plane.store(POSITION, [5, 6, 7]);
            world.count.set(0);
            plane.initialize(world, SOURCE);
            let (x, z) = if options & 8 != 0 {
                (-9 * 512, 7 * 512)
            } else {
                (5, 7)
            };
            let y = match options & 6 {
                0 => 612,
                4 => 132,
                _ => 612 + 0x20000,
            };
            assert_eq!(plane.point(ORIGIN), [x, 612, z]);
            assert_eq!(plane.point(POSITION), [x + i32::from(options & 1), y, z]);
            assert_eq!(
                plane.movement(),
                if options & 6 == 4 { RISING } else { NORMAL }
            );
            assert_eq!(world.count.get(), if options & 1 != 0 { 5 } else { 3 });
        }
        for authored in 0..=u8::MAX {
            r.set_u8(SOURCE + 56, authored);
            plane.properties(SOURCE);
            assert_eq!(
                plane.movement(),
                if authored == 2 { RETURNING } else { authored }
            );
        }
    });
}

#[test]
fn all_ten_levels_preserve_signed_health_rounding_and_arm_the_right_controllers() {
    let steps = [-3, -3, -2, -2, -1, -1, 0, 0, 1, 2];
    let deltas = [-6144, -4096, -2048, 0, 1056, 2112, 3168, 4224, 5280, 6336];
    for (level, &step) in steps.iter().enumerate() {
        for hp in i16::MIN..=i16::MAX {
            let maximum = i32::from(hp);
            let divisor = if step < 0 { 4 } else { 8 };
            let part = maximum / divisor - i32::from(maximum % divisor < 0);
            assert_eq!(
                scaled_health(level as i32, maximum),
                (step != 0).then_some((maximum + part * step) as u16)
            );
        }
        with_plane(|plane, world| {
            let r = plane.r;
            r.set_u32(MISSION + LEVEL, level as u32);
            r.set_u16(PLANE + 28, 350);
            r.set_u32(PLANE + SPEED, 65536);
            r.set_u16(SOURCE + 38, 0xffff);
            r.set_u16(SOURCE + 90, 0xffff);
            plane
                .initialize_captain(world, SOURCE, || (), || STATE_KEY)
                .unwrap();
            assert_eq!(r.u16(SOURCE + 38), if level == 0 { 0xfffe } else { 0xfffa });
            let bits = match level {
                0..=2 => 6,
                3..=6 => 2,
                _ => 0,
            };
            assert_eq!(r.u16(SOURCE + 90), 0xfff8 | bits);
            assert_eq!(plane.word(SPEED), 65536 + deltas[level]);
            assert_eq!(plane.half(28), if step == 0 { 350 } else { plane.half(30) });
            assert_eq!(
                world.events.borrow().as_slice(),
                [
                    Setup(SOURCE + 88, STATE_KEY + 80),
                    Setup(SOURCE + 104, STATE_KEY + 120)
                ]
            );
            assert_eq!(world.count.get(), if level == 0 { 2 } else { 3 });
        });
    }
}

#[test]
fn full_ground_queue_does_not_publish_an_air_budget() {
    for draw in 0..4 {
        assert_eq!(home_forces(0, draw), (0, Some(0)));
        for level in 1..=9 {
            let (ground, air) = home_forces(level, draw);
            assert_eq!(ground + air.unwrap_or(0), 10);
            assert_eq!(air.is_none(), ground == 10);
            assert_eq!(home_forces(level, draw + 4), (ground, air));
        }
    }
    assert_eq!(home_forces(1, 2), (10, None));
    assert_eq!(home_forces(u32::MAX, 3), (3, Some(7)));
    with_plane(|plane, world| {
        plane.r.set_u32(MISSION + LEVEL, 1);
        plane.r.set_u32(MISSION + 120, 19);
        world.draw.set(3);
        plane.forces(world);
        assert_eq!(plane.r.u32(MISSION + QUEUE + 4), 0);
        assert_eq!(plane.r.u32(MISSION + 120), 19);
    });
}
