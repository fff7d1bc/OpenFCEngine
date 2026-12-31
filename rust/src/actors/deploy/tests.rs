use super::*;
use crate::{actors::fields, records::fixture};
use core::cell::Cell;

const A: u32 = 0x490000;
const MODEL: u32 = A + 0x200;
const DEF: u32 = A + 0x400;
const CLIP_HEADER: u32 = A + 0x600;

#[derive(Default)]
struct Log {
    draws: Cell<u32>,
    selected: Cell<u32>,
    elapsed: Cell<u32>,
    event: Cell<u32>,
    impact: Cell<u16>,
    fires: Cell<u32>,
}

impl Armed for Log {
    fn draw(&self) -> u32 {
        self.draws.set(self.draws.get() + 1);
        19
    }
    fn select(&self, clip: u32, repeat: bool) {
        self.selected.set(clip + 256 * u32::from(repeat));
    }
    fn step(&self, elapsed: u32) -> u32 {
        self.elapsed.set(elapsed);
        self.event.get()
    }
    fn bounds(&self, _: i16) {}
    fn cadence(&self, _: u32, _: bool) -> bool {
        true
    }
    fn fire(&self) {
        self.fires.set(self.fires.get() + 1);
    }
    fn impact(&self, bands: u8, mask: u8) {
        self.impact.set(u16::from_be_bytes([bands, mask]));
    }
}

impl Events for Log {
    fn ranked(&self, _: Vec3, rank: i32) -> i32 {
        assert_eq!(rank, -130);
        0
    }
    fn initialize(&self, header: u32) {
        assert_eq!(header, CLIP_HEADER);
    }
    fn silence(&self, _: i8) {
        panic!()
    }
}

fn gun(r: Records<'_>) -> Deployment<'_, Log> {
    r.set_u32(A + 40, MODEL);
    r.set_u32(MODEL + 16, CLIP_HEADER);
    r.set_u32(MODEL + 52, CLIP_HEADER + 128);
    r.set_u16(DEF + 36, u16::MAX);
    r.set_u8(DEF + 53, 128);
    Deployment {
        r,
        actor: Actor::at(A).unwrap(),
        host: Log::default(),
    }
}

#[test]
fn signed_setup_fields_round_toward_zero_and_small_positive_speeds_still_move() {
    fixture(0x480000, 0x20000, |r| {
        let unit = gun(r);
        assert_eq!(BYTES, 276);
        for n in i16::MIN..=i16::MAX {
            let v = i32::from(n);
            r.set_u16(DEF + 58, n as u16);
            r.set_u16(DEF + 64, n as u16);
            r.set_u16(DEF + 66, n as u16);
            unit.initialize(DEF);
            let rate = v.signum() * (v.abs() * 16 / 300);
            let delay = 1 + v.signum() * (v.abs() * 4096 / 218);
            assert_eq!(
                r.u32(A + RATE) as i32,
                if (1..=18).contains(&v) { 1 } else { rate }
            );
            assert_eq!(r.u16(A + COUNTDOWN), delay as u16);
            assert_eq!(r.u32(A + PATH + 8) as i32, v * 16);
        }
    });
}

#[test]
fn starting_far_reverses_the_signed_path_and_only_groups_gain_a_bit() {
    fixture(0x480000, 0x20000, |r| {
        let unit = gun(r);
        r.set_u8(DEF + 52, START_FAR | CONCEAL);
        r.set_u16(DEF + 58, 204);
        r.set_u16(DEF + 60, (-3i16) as u16);
        r.set_u16(DEF + 64, 409);
        for code in [14, 255] {
            store_vector(r, A + 80, [7, 0, -16]);
            for i in 0..7 {
                r.set_u8(DEF + 70 + i, code);
            }
            unit.initialize(DEF);
            assert_eq!(vector(r, A + ANCHOR), [-41, 0, 3248]);
            assert_eq!(vector(r, A + PATH), [48, 0, -3264]);
            assert_eq!(r.u32(A + RATE), 21);
            assert_eq!(unit.groups(), code | 1);
            for i in 0..7 {
                assert_eq!(r.u8(A + CLIPS + i), if i == 5 { code | 1 } else { code });
            }
            assert_eq!(unit.actor.flags(r), 128);
        }
    });
}

#[test]
fn odd_and_single_unit_spans_keep_their_fixed_point_remainders() {
    assert_eq!(fraction(4, 0), 65536);
    assert_eq!(fraction(1, 1), -32768);
    assert_eq!(fraction(10, 10), 65535);
    assert_eq!(fraction(11, 11), 72089);
    assert_eq!(interval(0xfffffff0, 3), (-3i32) as u32);
    assert_eq!(interval(0x80000001, 0), 0x80000001);
}

#[test]
fn an_exact_return_waits_for_the_next_step_and_a_hidden_one_tick_delay_skips_the_draw() {
    fixture(0x480000, 0x20000, |r| {
        let unit = gun(r);
        r.set_u8(A + STATE, EXPOSED);
        r.set_u8(A + FLAGS, TRACK | CONCEAL);
        r.set_u16(A + HIDDEN_PERIOD, 1);
        r.set_u16(A + EXPOSED_PERIOD, 1);
        r.set_u32(A + RATE, 5);
        r.set_u32(A + LENGTH, 10);
        r.set_u32(A + PROGRESS, 10);
        store_vector(r, A + PATH, [-10, 0, 0]);
        unit.change(RETRACTING);
        assert_eq!(vector(r, A + DIRECTION), [-10, 0, 0]);
        unit.tick(2);
        assert_eq!((r.u32(A + PROGRESS), r.u16(A + COUNTDOWN)), (0, 17998));
        assert_eq!(unit.host.elapsed.get(), 10);
        unit.tick(1);
        assert_eq!(r.u16(A + COUNTDOWN), 0);
        assert_eq!(unit.host.elapsed.get(), 0);
        unit.tick(1);
        assert_eq!((unit.state(), unit.actor.flags(r)), (HIDDEN, 129));
        assert_eq!(unit.host.draws.get(), 0);
        unit.change(EXPOSED);
        assert_eq!((unit.actor.flags(r), unit.host.draws.get()), (0, 1));
    });
}

#[test]
fn deployment_turns_toward_the_slot_even_after_the_occupant_changes() {
    fixture(0x480000, 0x20000, |r| {
        let unit = gun(r);
        let other = A + 0x800;
        let saved_id = A + WEAPON + cadence::TARGET_ID;
        r.set_u8(A + FLAGS, TRACK);
        r.set_u32(A + TARGET, other);
        r.set_u32(saved_id, 7);
        r.set_u32(other + fields::ID, 0x10007);
        r.set_u32(other + fields::CENTER, 512);
        unit.aim(128);
        assert_eq!(r.u16(A + YAW), 1024);
        assert_eq!(r.u32(saved_id), 7);
    });
}

#[test]
fn spinning_wins_over_tracking_and_death_holds_until_the_exact_event() {
    fixture(0x480000, 0x20000, |r| {
        let unit = gun(r);
        r.set_u8(A + STATE, EXPOSED);
        r.set_u8(A + FLAGS, SPIN | TRACK | MANUAL);
        r.set_u32(A + TARGET, DEF);
        r.set_u32(A + WEAPON, DEF);
        r.set_u16(A + COUNTDOWN, 1);
        r.set_u16(A + YAW, 4090);
        unit.host.event.set(4);
        unit.tick(2);
        assert_eq!((r.u16(A + YAW), unit.host.fires.get()), (10, 1));
        r.set_u8(A + 32, 42);
        r.set_u8(A + 25, 0xf5);
        r.set_u8(A + DEATH, 255);
        assert!(!unit.stop());
        r.set_u8(A + DEATH, 23);
        assert!(unit.stop() && unit.stop());
        assert_eq!(unit.host.impact.get(), 0x2a1e);
        assert_eq!(unit.host.selected.get(), 279);
        unit.host.event.set(134);
        unit.tick(2);
        assert_eq!((unit.state(), unit.actor.health(r)), (DYING, 1));
        unit.host.event.set(7);
        unit.tick(2);
        assert_eq!((unit.state(), unit.actor.health(r)), (FINISHED, -1));
        assert!(!unit.stop());
    });
}
