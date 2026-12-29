use super::*;
use crate::flight::tests::{PLANE, with_plane};

#[test]
fn every_pursuit_interval_uses_a_signed_product_and_unsigned_shift() {
    for word in 0..=u16::MAX {
        let signed = i32::from(word as i16);
        for sample in 0..256 {
            let bonus = (sample * signed) as u32 / 1024;
            assert_eq!(
                interval_delay(word, 0x1234_ff00 | sample as u32),
                word.wrapping_add(bonus as u16)
            );
        }
    }
}

#[test]
fn inclusive_radius_checks_cross_both_sign_boundaries() {
    for limit in 0..=i32::from(i16::MAX) {
        let high = (-1i32).wrapping_add(limit * 256 + 255);
        let low = i32::MIN.wrapping_sub(limit * 256);
        assert!(within(high, -1, limit));
        assert!(within(low, i32::MIN, limit));
        assert!(!within(high + 1, -1, limit));
        assert!(!within(low.wrapping_sub(1), i32::MIN, limit));
    }
    assert!(!within(0, 0, -1));
    assert!(!within(0, i32::MIN, 8388607));
    assert!(within(0, i32::MIN, 8388608));
}

#[test]
fn home_draws_both_axes_and_honors_the_falling_and_captain_exceptions() {
    with_plane(|plane, world| {
        let r = plane.r;
        r.set_u8(PLANE + 22, 9);
        for movement in 0..=255 {
            r.set_u8(PLANE + MOVEMENT, movement);
            world.count.set(0);
            plane.home(world);
            assert_eq!(world.count.get(), if movement == 3 { 0 } else { 2 });
        }
        r.set_u8(PLANE + MOVEMENT, NORMAL);
        for class in 0..=255 {
            r.set_u8(PLANE + 22, class);
            world.count.set(0);
            plane.home(world);
            assert_eq!(world.count.get(), if class == 37 { 0 } else { 2 });
        }
        for radius in [-32768, -9, -1, 0, 1, 7, 8, 32767] {
            r.set_u16(PLANE + LIMIT_X, radius as u16);
            for sample in 0..2048 {
                world.draw.set(0xffff_f800 | sample as u32);
                plane.home(world);
                let delta = (sample - 1024) * radius;
                assert_eq!(
                    plane.word(GOAL),
                    (delta - if delta < 0 { 7 } else { 0 }) / 8
                );
            }
        }
    });
}

#[test]
fn vertical_correction_covers_edges_dead_zone_and_wrapped_height() {
    with_plane(|plane, _| {
        let r = plane.r;
        r.set_u16(PLANE + LOWER, (-512i16) as u16);
        r.set_u16(PLANE + UPPER, 1024);
        r.set_u32(PLANE + LOWER_SCALE, 8 * 65536);
        r.set_u32(PLANE + UPPER_SCALE, 4 * 65536);
        for (height, lift) in [
            (-40961, 6144),
            (-40960, 6144),
            (-40959, 6143),
            (-32769, 0),
            (-32768, 0),
            (-32767, 0),
            (-16385, -6144),
            (-16384, -6144),
            (-16383, -6144),
        ] {
            r.set_u32(PLANE + POSITION + 4, height as u32);
            assert_eq!(plane.vertical(-32768), lift);
        }
        for sign in [-1, 1] {
            r.set_u32(PLANE + POSITION + 4, (-sign) as u32);
            for lift in [511, 512, 513] {
                let fraction = (lift * 65536 + 6143) / 6144;
                let scale = if sign > 0 { LOWER_SCALE } else { UPPER_SCALE };
                let value = if sign > 0 {
                    fraction
                } else {
                    lift * 65536 / 6144
                };
                r.set_u32(PLANE + scale, (value as u32) << 16);
                assert_eq!(plane.vertical(0), if lift > 512 { sign * lift } else { 0 });
            }
        }
        r.set_u16(PLANE + HEIGHT, 1);
        r.set_u16(PLANE + UPPER, 1);
        r.set_u32(PLANE + POSITION + 4, 0x8000_0000);
        assert_eq!(plane.vertical(0x7fff_fff0), -6144);
    });
}

#[test]
fn banked_travel_uses_wrapping_products_and_truncates_negative_loss() {
    assert_eq!(cruise(0, 27962, 8), 54);
    for up in [-32768, 32768] {
        assert_eq!(cruise(up, 27962, 8), 463);
    }
    assert_eq!(cruise(65536, 27962, 8), 873);
    assert_eq!(cruise(65536, -27962, 8), -874);
    assert_eq!(cruise(65673, 131072, 1), 514);
    assert_eq!(cruise(65536, 0x40000001, 4), 0);
    assert_eq!(cruise(65536, 0x40000000, 1), -4194304);
    assert_eq!(cruise(i32::MIN, 131072, 1), 32);
}

#[test]
fn death_skips_the_scatter_roll_for_the_captain_and_when_already_falling() {
    with_plane(|plane, world| {
        for class in 0..=255 {
            plane.r.set_u8(PLANE + 22, class);
            for roll in 0..16 {
                plane.r.set_u8(PLANE + MOVEMENT, NORMAL);
                world.draw.set(0xffff_fff0 + roll);
                world.count.set(0);
                let scatters = class == 37 || roll < 10;
                assert_eq!(plane.stop(world), scatters);
                let draws = u32::from(class != 37) + 3 * u32::from(scatters);
                assert_eq!(world.count.get(), draws);
                if scatters {
                    assert_eq!(plane.point(BANK), [2032 + roll as i32; 3]);
                    assert_eq!(plane.movement(), FALLING);
                    assert!(plane.stop(world));
                    assert_eq!(world.count.get(), draws);
                }
            }
        }
        plane.r.set_u8(PLANE + MOVEMENT, WAIT_RESET);
        assert!(!plane.stop(world));
    });
}
