use super::*;
use crate::records::fixture;
use core::cell::Cell;
const BASE: u32 = 0x480000;
const OWNER: u32 = 0x481000;
const DEF: u32 = OWNER + 0x100;
const ENTRIES: u32 = OWNER + 0x200;
#[derive(Default)]
struct Fixture {
    capacity: Cell<u32>,
    released: Cell<u32>,
}
impl Services for Fixture {
    fn allocate(&self, size: u32) -> u32 {
        if size == OWNER_BYTES {
            return OWNER;
        }
        assert_eq!(size, LEAF_BYTES * LEAVES);
        self.capacity.get()
    }
    fn release(&self, block: u32) {
        self.released.set(block);
    }
    fn draw(&self) -> u32 {
        panic!("fixed orientation")
    }
    fn notify(&self, _: u32, _: u32, _: u32, _: u32, _: u32) -> u32 {
        panic!("unattached")
    }
    fn spawn_sprite(&self, _: Records<'_>, _: u32) {
        panic!("no sprites")
    }
    fn move_sprite(&self, _: Records<'_>, _: u32) {
        panic!("no sprites")
    }
    fn release_sprite(&self, _: Records<'_>, _: u32) {
        panic!("no sprites")
    }
    fn floor(&self, _: Records<'_>, _: u32) -> i32 {
        1
    }
}

#[test]
fn local_trails_keep_rotation_and_leave_parent_translation_to_drawing() {
    fixture(BASE, 65536, |r| {
        let trail = Trail::at(r, OWNER);
        r.set_u16(OWNER + POLICY, LOCAL);
        store_vector(r, OWNER + ORIGIN, [7, 9, 13]);
        let pose = Pose {
            basis: [[0, 0, -65536], [0, 65536, 0], [65536, 0, 0]],
            origin: [30, 40, 50],
        };
        assert_eq!(trail.tip(pose), [13, 9, -7]);
        r.set_u16(OWNER + POLICY, 0);
        store_vector(r, OWNER + OFFSET, [7, 9, 13]);
        assert_eq!(trail.tip(pose), [37, 49, 63]);
    })
}

#[test]
fn failed_pool_returns_the_owner_and_final_timeout_differs_from_stop() {
    fixture(BASE, 65536, |r| {
        let f = Fixture::default();
        assert_eq!(Trail::create(r, DEF, &f), 0);
        assert_eq!(f.released.get(), OWNER);
        f.capacity.set(ENTRIES);
        r.set_u16(DEF + 86, SWEPT);
        assert_eq!(Trail::create(r, DEF, &f), OWNER);
        let trail = Trail::at(r, OWNER);
        assert_eq!(trail.message(&f, 8), Some(0));
        assert_ne!(r.u16(OWNER + BEHAVIOR) & NO_EMISSION, 0);
        assert_eq!(r.u8(OWNER + FLAGS) & REMOVE, 0);
        assert_eq!(trail.message(&f, 7), Some(1));
        assert_ne!(r.u8(OWNER + FLAGS) & REMOVE, 0);
    });
}
#[test]
fn a_new_floor_hit_keeps_the_tail_until_next_visit() {
    fixture(BASE, 65536, |r| {
        let f = Fixture::default();
        f.capacity.set(ENTRIES);
        r.set_u16(DEF + 86, CHECK_FLOOR | RETIRE_EMPTY);
        r.set_u8(DEF + 65, 255);
        assert_eq!(Trail::create(r, DEF, &f), OWNER);
        let trail = Trail::at(r, OWNER);
        assert_eq!(trail.message(&f, 0), Some(1));
        r.set_u16(OWNER + SPACING, 128);
        r.set_u32(OWNER + ORIGIN, 4096);
        Trail::update(r, OWNER, 178, &f);
        assert_eq!(trail.head(), ENTRIES + 2 * LEAF_BYTES);
        for id in [ENTRIES, ENTRIES + LEAF_BYTES, trail.head()] {
            assert_eq!(r.u8(id + 42), 2);
            assert_eq!(r.u8(id + 20), 1);
            assert_eq!(r.u8(id + 24) & 1, 1);
        }
        assert_eq!(trail.message(&f, 7), Some(1));
        Trail::update(r, OWNER, 0, &f);
        assert_eq!(trail.head(), 0);
        assert_ne!(r.u8(OWNER + FLAGS) & REMOVE, 0);
    });
}
#[test]
fn the_width_divisor_is_narrower_than_the_travel_duration() {
    fixture(BASE, 65536, |r| {
        let f = Fixture::default();
        f.capacity.set(ENTRIES);
        for axis in 0..3 {
            r.set_u16(DEF + 66 + 2 * axis, 24576);
        }
        r.set_u16(DEF + 54, 350);
        r.set_u16(DEF + 78, 4096);
        r.set_u16(DEF + 72, 9000);
        r.set_u8(DEF + 56, 100);
        r.set_u8(DEF + 59, 190);
        assert_eq!(Trail::create(r, DEF, &f), OWNER);
        assert_eq!(r.u16(OWNER + WIDTH_RATE), 175);
        assert_eq!(r.u16(OWNER + RATE), 15);
        assert_eq!(r.u16(OWNER + BEHAVIOR) & (MOVING | SWEPT), MOVING | SWEPT);
    });
}
#[test]
fn arithmetic_scales_preserve_the_original_narrowing_order() {
    for i in i16::MIN..=i16::MAX {
        let wide = i32::from(i);
        let direction = wide * 65536;
        for speed in [i16::MIN, -3, 0, 9, 4096, i16::MAX] {
            let product = (i64::from(direction).div_euclid(16) * i64::from(speed)) as i32;
            assert_eq!(axis(direction, speed.into()), product.div_euclid(4096));
        }
        for change in [-255, -19, 0, 113, 255] {
            assert_eq!(
                rate(change, wide),
                if wide < 16 { 0 } else { (change * 4096) / wide }
            );
        }
    }
}
