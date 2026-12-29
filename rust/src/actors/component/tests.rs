use super::*;
use crate::{
    actors::{messages, wreckage::Tick},
    contacts::{store_vector, vector},
    records::fixture,
    targeting::search::Query,
};
use core::cell::Cell;

const GUN: u32 = 0x490000;
const BASE: u32 = 0x490200;
const OTHER: u32 = 0x490400;
const DEF: u32 = 0x490600;
const REFS: u32 = 0x490800;
const MODEL: u32 = 0x490a00;
const BOXES: u32 = 0x490b00;

fn scenario(f: impl FnOnce(Records<'_>, Actor)) {
    fixture(0x480000, 0x0a0000, |r| {
        let gun = Actor::at(GUN).unwrap();
        r.set_u32(GUN + 40, MODEL);
        r.set_u32(MODEL + 52, BOXES);
        r.set_u16(DEF + 36, u16::MAX);
        r.set_u16(0x48b8c8 + 2048, 32768);
        f(r, gun);
    });
}

struct Dual<'a>(Records<'a>);
impl Assembly for Dual<'_> {
    fn common(&self) {
        assert_eq!(self.0.u8(DEF + FIRST), 0);
        assert_eq!(self.0.u8(DEF + SECOND), 9);
    }
    fn references(&self) -> u32 {
        REFS
    }
    fn base(&self, link: Link) -> u32 {
        assert_eq!(
            (link.definition, link.model_slot, link.remains_slot),
            (DEF, 111, 222)
        );
        assert_eq!(self.0.u16(DEF + FIRST), 7);
        BASE
    }
    fn second(&self) -> u32 {
        let r = self.0;
        assert_eq!(r.u8(DEF + KIND), 6);
        assert_eq!(r.u16(DEF + DEF_YAW), 321);
        assert_eq!(r.u32(BASE + 180), GUN);
        assert_eq!(r.u32(GUN + LINK), BASE);
        assert_eq!(r.u32(BASE + 36), 0x00a0_0000);
        assert_eq!(r.u32(GUN + 36), 0x0080_0000);
        r.set_u32(OTHER + 40, MODEL);
        OTHER
    }
    fn ranked(&self, _: Vec3, _: i32) -> i32 {
        unreachable!()
    }
    fn clip(&self, _: u32, _: u32) {
        unreachable!()
    }
}

#[test]
fn second_gun_restores_class_yaw_and_mounts_but_leaves_the_new_resources() {
    scenario(|r, gun| {
        r.set_u8(DEF + KIND, TWO_GUNS);
        r.set_u8(DEF + FIRST, 7);
        r.set_u8(DEF + SECOND, 9);
        r.set_u16(DEF + DEF_YAW, 123);
        r.set_u16(DEF + 66, 321);
        r.set_u8(DEF + OPTIONS, HIDE_GUN | SPIN | SCAN | LIMITED);
        r.set_u32(REFS + 24, 111);
        r.set_u32(REFS + 32, 222);
        for i in 0..4 {
            r.set_u32(REFS + 36 + 4 * i, i + 1);
        }
        store_vector(r, BASE + 80, [11, 22, 33]);
        assemble(r, gun, DEF, &Dual(r));
        assert_eq!(r.u8(DEF + KIND), 33);
        assert_eq!(r.u16(DEF + DEF_YAW), 123);
        assert_eq!(r.u16(DEF + FIRST), 0x0907);
        assert_eq!(r.u8(DEF + OPTIONS), HIDE_GUN | SCAN | LIMITED);
        assert_eq!(r.u8(GUN + FLAGS), TRACKING | LIMIT_YAW);
        for i in 0..4 {
            assert_eq!(r.u32(REFS + 4 + 4 * i), i + 1);
        }
        assert_eq!(r.u32(OTHER + LINK), BASE);
        assert_eq!(r.u32(OTHER + EXTRA), GUN);
        assert_eq!(r.u32(GUN + EXTRA), OTHER);
        for a in [GUN, OTHER] {
            assert_eq!(vector(r, a + 80), [11, 22, 33]);
            assert_eq!(vector(r, a + 92), [11, 22, 33]);
        }
        assert!(!accepts(r, gun, OTHER));
        assert!(!accepts(r, gun, BASE));
        assert!(accepts(r, gun, GUN));
        gun.set_flags(r, 0x0200_0000);
        r.set_u16(GUN + 28, 0xfffc);
        mirror(r, gun);
        mark(r, gun);
        assert_eq!(r.u32(BASE + 36), 0x02a0_0008);
        assert_eq!(r.u32(OTHER + 36), 0x0280_0008);
        assert_eq!(r.u16(BASE + 28), 0xfffc);
        assert_eq!(r.u16(OTHER + 28), 0xfffc);
    });
}

#[test]
fn unregister_precedes_release_and_can_suppress_the_score() {
    // The actor's flag word aliases the first entry. Unregistering moves
    // the second support into that slot before checking capture eligibility.
    scenario(|r, _| {
        const LIST: u32 = 0x4a39c8;
        let point = Actor::at(LIST - 36).unwrap();
        r.set_u8(point.key() + 22, class::CAPTURE);
        r.set_u8(point.key() + FLAGS, SUPPORT);
        r.set_u8(point.key() + capture::SIDE, 1);
        terrain::register_support(r, point, 0);
        terrain::register_support(r, Actor::at(0x0400_0000).unwrap(), 1);
        // Any award would try to read the deliberately unmapped pilot.
        r.set_player(0, 0xff110000);
        release(r, point);
        assert_eq!(point.flags(r), 0x0400_0000);
    });
}

#[test]
fn setup_rates_and_live_tracking_have_different_precedence() {
    assert_eq!(BYTES, MODELS + 4 * MODEL_COUNT);
    for value in i16::MIN..=i16::MAX {
        for divisor in [218, 300] {
            let scaled = 16 * i32::from(value) / divisor;
            assert_eq!(
                i32::from(rate(value.into(), divisor) as i16),
                scaled.div_euclid(16)
            );
        }
    }
    scenario(|r, gun| {
        for value in 0..=u8::MAX {
            assert_eq!(linked(value), matches!(value, 8 | 33 | 36));
            r.set_u8(DEF + OPTIONS, value);
            configure(r, gun, DEF);
            let mode = r.u8(GUN + FLAGS);
            assert_eq!(mode & TRACKING != 0, value & 5 != 0);
            assert_eq!(mode & SPINNING != 0, value & 13 == 8);
            assert_eq!(mode & AIM_PITCH != 0, value & 2 != 0);
            assert_eq!(mode & USE_CADENCE != 0, value & 1 != 0);
            assert_eq!(
                r.u8(DEF + OPTIONS),
                if value & 5 != 0 { value & !8 } else { value }
            );
        }
    });
}

#[derive(Default)]
struct Scan(Cell<u32>);
impl cadence::Events for Scan {
    fn compacting(&self, _: Actor, _: u32) {}
    fn draw(&self) -> u32 {
        unreachable!()
    }
    fn announce(&self, _: Records<'_>, _: u32, _: bool, _: u32, _: Actor) {
        unreachable!()
    }
    fn retained(&self, _: Records<'_>, _: Actor, _: Actor, _: u32, _: u32) -> bool {
        unreachable!()
    }
    fn find(&self, r: Records<'_>, source: Actor, query: Query) -> Option<Actor> {
        assert_eq!(source.key(), GUN);
        assert_eq!(r.u16(GUN + COUNTDOWN), 0);
        assert_eq!((query.field, query.value, query.mode), (3, u32::MAX, 1));
        assert_eq!(
            (query.range, query.cutoff, query.prefer_priority),
            (512, 0xffff0000, 0)
        );
        self.0.set(self.0.get() + 1);
        Actor::at(OTHER)
    }
    fn fire(&self, _: Records<'_>, _: u32, _: Actor, _: u32, _: u8) -> u8 {
        unreachable!()
    }
}
impl aiming::Events for Scan {
    fn step(&self, _: Records<'_>, _: Actor, _: u32) -> u32 {
        unreachable!()
    }
    fn bounds(&self, _: Records<'_>, _: Actor, _: i16) {
        unreachable!()
    }
    fn stage(&self, _: Records<'_>, _: Actor) {
        unreachable!()
    }
}

#[test]
fn independent_scan_fires_at_zero_but_surface_gap_must_be_strictly_smaller() {
    scenario(|r, gun| {
        let host = Scan::default();
        let changes = Tick::new();
        r.set_u8(GUN + FLAGS, TRACKING);
        r.set_u8(GUN + FIELD, 3);
        r.set_u16(GUN + VALUE, u16::MAX);
        r.set_u16(GUN + RANGE, 32);
        r.set_u16(GUN + RATE, 4096);
        r.set_u16(GUN + COUNTDOWN, 1);
        r.set_u32(OTHER + 8, 0x10007);
        r.set_u32(OTHER + 92, 512);
        update(r, gun, 1, &host, &changes);
        assert_eq!(host.0.get(), 1);
        assert_eq!(r.u16(GUN + COUNTDOWN), 1500);
        assert_eq!(r.u16(GUN + YAW), 0);
        assert_eq!(r.u32(GUN + SCAN_ID), 0x10007);
        r.set_u32(OTHER + 104, 1);
        update(r, gun, 1, &host, &changes);
        assert_eq!(r.u16(GUN + YAW), 1024);
        r.set_u32(OTHER + 8, 7);
        update(r, gun, 1, &host, &changes);
        assert_eq!(r.u16(GUN + YAW), 0);
        r.set_u8(GUN + FIELD, 0);
        update(r, gun, 1, &host, &changes);
        assert_eq!(r.u16(GUN + YAW), 2048);
        assert_eq!(r.u16(GUN + COUNTDOWN), 1498);
        assert_eq!(host.0.get(), 1);
    });
}

#[test]
fn only_handled_commands_leave_the_inbox_and_a_late_model_is_visible() {
    scenario(|r, gun| {
        let host = Scan::default();
        let changes = Tick::new();
        let slot = |i| messages::slot(gun, i);
        r.set_u8(GUN + 22, 30);
        r.set_u32(GUN + 40, 0);
        r.set_u32(GUN + MODELS + 12, MODEL);
        for code in 0..=u8::MAX {
            r.set_u16(slot(0), u16::from(code) | 0xff00);
            update(r, gun, 0, &host, &changes);
            assert_eq!(
                r.u8(slot(0)),
                if (41..=46).contains(&code) { 0 } else { code }
            );
            if (41..=44).contains(&code) {
                assert_eq!(r.u8(GUN + FIELD), code - 40);
                assert_eq!(r.u16(GUN + VALUE), 255);
            }
        }
        for (index, command) in [0x0033, 0x032e, 0x002d, 0x0108].into_iter().enumerate() {
            r.set_u16(slot(index as u32), command);
        }
        update(r, gun, 0, &host, &changes);
        assert_eq!(r.u16(slot(0)), 0x0033);
        assert_eq!(r.u16(slot(1)), 0x0108);
        assert_eq!(r.u8(slot(2)), 0);
        assert_eq!(r.u32(GUN + 40), MODEL);
        assert_eq!(r.u8(GUN + FLAGS), INHIBITED);
    });
}
