use super::*;
use crate::{actors::pilots, records::fixture};
use motion::{Mode::*, advance, bounce, passed, rate, reverse_start, rise, velocity};

#[test]
fn commands_are_bytes_but_only_the_low_bit_controls_a_bounce() {
    let modes = [Yaw, SlideFirst, SlideThird, Rise, Pitch, Roll];
    for raw in 0..=u8::MAX {
        assert_eq!(
            motion::Mode::from(raw),
            modes.get(usize::from(raw)).copied().unwrap_or(Unknown)
        );
        assert_eq!(bounce(raw), u8::from(raw % 2 == 0));
        assert_eq!(reverse_start(raw), (257 - u16::from(raw)) as u8);
        for speed in [7, -7, i32::MIN] {
            let sign = if raw == 0 { -1i64 } else { 1 };
            assert_eq!(velocity(speed, raw), (i64::from(speed) * sign) as i32);
        }
    }
    for value in i16::MIN..=i16::MAX {
        let v = i32::from(value);
        assert_eq!(rate(v), v.signum() * (v.abs() / 300));
    }
    assert_eq!(rate(i32::MAX), 7158278);
    assert_eq!(rate(i32::MIN), -7158278);
}

#[test]
fn all_turns_take_the_short_arc_including_the_positive_half_turn() {
    let travels = [
        0,
        1,
        -1,
        65536,
        -65536,
        65535,
        -65535,
        65537,
        -65537,
        i32::MIN,
        i32::MAX,
        134217728,
        -134217728,
    ];
    for turn in 0..4096 {
        let start = (turn * 13 + 4053) % 4096;
        let heading = start - 4096;
        for travel in travels {
            let step = travel.div_euclid(65536);
            for mode in [Yaw, Pitch, Roll] {
                let initial = if mode == Yaw { heading } else { 0 };
                let expected = (initial + step).rem_euclid(4096);
                assert_eq!(mode.end_angle(heading, travel), expected);
                let mut angles = [heading, 0, 0];
                angles[match mode {
                    Yaw => 0,
                    Pitch => 1,
                    _ => 2,
                }] = expected;
                assert_eq!(mode.angles(heading, expected), angles);
            }
            let target = (start + turn) % 4096;
            let arc = if turn <= 2048 { turn } else { turn - 4096 };
            let delta = arc.signum() * step.abs().min(arc.abs());
            assert_eq!(
                advance(start, target, travel),
                (start + delta).rem_euclid(4096)
            );
        }
    }
}

#[test]
fn slide_compares_coordinates_but_rise_compares_the_wrapped_gap() {
    let values = [
        0,
        1,
        2,
        65536,
        i32::MAX - 1,
        i32::MAX,
        i32::MIN,
        i32::MIN + 1,
        i32::MIN + 65536,
        0x9000_0007u32 as i32,
        -65536,
        -2,
        -1,
    ];
    for here in values {
        for there in values {
            for speed in values {
                let side = i64::from(here) - i64::from(there);
                assert_eq!(
                    passed(here, there, speed),
                    if speed <= 0 { side < 0 } else { side > 0 }
                );
                for elapsed in values {
                    let proposed = (i64::from(here) + i64::from(speed) * i64::from(elapsed)) as i32;
                    let residual = (i64::from(proposed) - i64::from(there)) as i32;
                    let crossed = i64::from(speed) * i64::from(residual) > 0;
                    let expected = if crossed { there } else { proposed };
                    assert_eq!(rise(here, there, speed, elapsed as u32), expected);
                }
            }
        }
    }
    assert!(passed(3, 5, 0));
    assert_eq!(rise(3, 5, 0, 1), 3);
}

const KEY: u32 = 0x490000;
const PILOT: u32 = KEY + 512;
const STATE: u32 = PILOT + 512;
const MODEL: u32 = STATE + 512;
const BOXES: u32 = MODEL + 512;
const DEF: u32 = BOXES + 512;

struct Host;
impl Services for Host {
    fn height(&self, _: Records<'_>, _: Vec3) -> i32 {
        100
    }
    fn ranked(&self, _: Records<'_>, _: Vec3, rank: i32) -> i32 {
        assert_eq!(rank, -1);
        100
    }
    fn stop(&self, _: i8) {
        unreachable!()
    }
    fn sound(&self, _: u8, _: i32, _: i32) {
        unreachable!()
    }
}

#[test]
fn a_rider_in_the_second_slot_uses_the_lift_after_contact_delay() {
    fixture(0x480000, 0xa0000, |r| {
        let actor = Actor::at(KEY).unwrap();
        let lift = Surface::Lift;
        assert_eq!(lift.size(), 208);
        r.set_u32(KEY + 40, MODEL);
        r.set_u32(MODEL + 52, BOXES);
        r.set_u8(DEF + 36, 2);
        r.set_u8(DEF + 37, 1);
        r.set_u16(DEF + 40, 2);
        r.set_u16(DEF + 50, 300);
        r.set_u8(DEF + 56, 1);
        lift.initialize(r, &Host, actor, DEF);
        r.set_player(1, PILOT);
        r.set_u32(PILOT + pilots::SUPPORT, KEY);
        r.set_u32(PILOT + pilots::BLOCK, STATE);
        r.set_u32(STATE + 64, 3);
        lift.tick(r, &Host, actor, 20);
        assert_eq!(r.u32(KEY + Y), 100);

        r.set_u32(STATE + 64, 0);
        lift.contact(r, actor);
        lift.tick(r, &Host, actor, 20);
        assert_eq!(r.u32(KEY + Y), 100);
        lift.tick(r, &Host, actor, 1);
        assert_eq!(r.u32(KEY + Y), 116);
        r.set_player(1, 0);
        lift.tick(r, &Host, actor, 4);
        assert_eq!(r.u32(KEY + Y), 132);
        assert_eq!(actor.shape().center(r)[1], 132);
        lift.release(r, actor);
    });
}

#[test]
fn fixed_and_moving_supports_share_the_same_registry() {
    fixture(0x480000, 0x30000, |r| {
        let actor = Actor::at(KEY).unwrap();
        let other = Actor::at(PILOT).unwrap();
        for body in [actor, other] {
            r.set_u32(body.key() + 40, MODEL);
        }
        r.set_u32(MODEL + 52, BOXES);
        r.set_u8(DEF + 42, 31);
        Surface::Fixed.initialize(r, &Host, actor, DEF);
        r.set_u8(DEF + 37, 4);
        Surface::Moving.initialize(r, &Host, other, DEF);
        assert_eq!(r.u32(0x4a3020), 2);
        assert_eq!(r.u8(0x4a39c8 + 4), 31);
        Surface::Fixed.release(r, actor);
        assert_eq!(r.u32(0x4a39c8), PILOT);
        assert_eq!(r.u8(0x4a39c8 + 4), 0);
        Surface::Moving.release(r, other);
        assert_eq!(r.u32(0x4a3020), 0);
    });
}
