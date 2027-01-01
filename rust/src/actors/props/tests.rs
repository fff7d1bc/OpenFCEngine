use super::*;
use crate::cells::{cell_index, mask};
use crate::records::fixture;
use placement::cadence;
use update::{countdown, frame, offset, phase};

#[test]
fn authored_and_script_intervals_have_distinct_rate_one_rules() {
    for rate in 0..=u8::MAX {
        let expected = match rate {
            0 => 0,
            1 => 255,
            n => 300 / u32::from(n),
        };
        assert_eq!(u32::from(cadence(rate)), expected);
    }
    assert_eq!(script_interval(0), None);
    assert_eq!(script_interval(301), Some(0));
    assert_eq!(script_interval(-7), Some(214));
    for rate in i16::MIN..=i16::MAX {
        if rate != 0 {
            assert_eq!(
                script_interval(i32::from(rate)),
                Some((300 / i64::from(rate)) as u8)
            );
        }
    }
}

#[test]
fn running_countdown_wraps_before_the_expiry_check() {
    assert_eq!(countdown(cadence(1), 0, 0), (255, 1));
    for ticks in 1..=255u16 {
        for step in 0..8 {
            let left = (ticks + 256 - step) % 256;
            for current in 0..4 {
                let next = if left == 0 || left > 240 {
                    i32::from(current != 1)
                } else {
                    current
                };
                assert_eq!(
                    countdown(ticks as u8, step as u8, current),
                    (left as u8, next)
                );
            }
        }
    }
}

#[test]
fn reflected_frames_and_turns_keep_signed_endpoints() {
    assert_eq!(
        [0, 2, 4, 6, 8, 10, 12].map(|t| frame(t, 4, 2, true)),
        [0, 1, 2, 3, 2, 1, 0]
    );
    assert_eq!(frame(u32::MAX, 4, 1, true), -1);
    assert_eq!(frame(u32::MAX, 4, 1, false), 3);
    assert_eq!(frame(41, 1, 7, true), 0);
    assert_eq!(phase(0, -1), 4095);
    assert_eq!(phase(u32::MAX, -128), 127);
    assert_eq!(
        [0, 1024, 2048, 3072].map(|p| offset(p, 1024)),
        [0, -512, 0, 512]
    );
}

#[test]
fn x_indexes_rows_and_z_indexes_columns() {
    let size = 1 << 17;
    let index = cell_index(2 * size - 1, 3 * size, 5);
    assert_eq!(index, 8);
    assert_eq!(cell(100, index), 164);
    assert_eq!(cell(100, index) + STAMP, 168);
    assert_eq!(cell_index(-1, 0, 5), 0u32.wrapping_sub(5));
    assert_eq!(cell_index(0, -1, 5), u32::MAX);
    assert_eq!(mask(0, 0, 0, 0), 0x8000);
    assert_eq!(mask(1 << 15, 3 << 15, 0, 0), 0x0100);
    assert_eq!(mask(0, 0, 1 << 17, 1 << 17), u16::MAX);
}

const GRID_BASE: u32 = 0x490000;
const TABLE: u32 = 0x490100;
const SCENERY: u32 = 0x490300;
const WRECK: u32 = 0x490400;
const MODEL: u32 = 0x490500;
const BOXES: u32 = 0x490600;
const DEFINITION: u32 = 0x490700;
const FIELDS: u32 = 0x490800;
const POSE: u32 = 0x490b00;

struct Host;
impl Services for Host {
    fn allocate(&self, pool: u32) -> u32 {
        pool
    }
    fn release(&self, _: u32, _: u32) {
        unreachable!()
    }
    fn ranked(&self, _: Records<'_>, _: Vec3, rank: i32) -> i32 {
        assert_eq!(rank, -1);
        100
    }
    fn draw(&self, _: Records<'_>, _: u32) {
        unreachable!()
    }
    fn start_voice(&self, _: u8, _: u32, _: Vec3) -> i32 {
        unreachable!()
    }
    fn move_voice(&self, _: i8, _: Vec3) {
        unreachable!()
    }
    fn priority(&self, voice: i8) -> u8 {
        assert_eq!(voice, 4);
        1
    }
    fn stop_voice(&self, _: i8) {
        unreachable!()
    }
}

#[test]
fn wrapped_deadline_appends_and_a_mask_miss_stamps_the_cell() {
    fixture(0x480000, 0xa0000, |r| {
        r.set_u32(GRID, GRID_BASE);
        r.set_u32(COLUMNS, 5);
        r.set_u32(ROWS, 5);
        r.set_u32(MODEL + 52, BOXES);
        r.set_u32(POOL, SCENERY);
        r.set_u16(DEFINITION + 26, (-2i16) as u16);
        assert!(create(
            r,
            &Host,
            Request::Mission {
                definition: DEFINITION
            },
            MODEL,
            u32::MAX
        ));
        assert_eq!(Prop(SCENERY).shape().pose(r).origin[1], 68);

        r.set_u32(POOL, WRECK);
        r.set_u32(CLOCK, 0x7fff_fff0);
        let wreck = Request::Wreck {
            number: 12,
            pose: POSE,
        };
        assert!(create(r, &Host, wreck, MODEL, 18000));
        assert_eq!(r.u32(GRID_BASE), SCENERY);
        assert_eq!(r.u32(SCENERY + NEXT), WRECK);
        assert_eq!(r.u32(WRECK + NEXT), 0);

        edit(r, &Host, 12, 27, 0);
        r.set_u32(CLOCK, 55);
        r.set_u32(FIELDS, 1);
        visit(r, &Host, 0, 0, FIELDS);
        assert_eq!(r.u32(GRID_BASE + STAMP), 55);
        edit(r, &Host, 0, 27, 0);
        r.set_u32(CLOCK, 56);
        visit(r, &Host, 0, 0, FIELDS);
        assert_eq!(r.u32(GRID_BASE + STAMP), 55);
    });
}

#[test]
fn voice_scan_reaches_the_last_occupied_slot_and_ages_free_gaps() {
    fixture(0x490000, 0x20000, |r| {
        r.set_u32(AUDIO, TABLE);
        r.set_u32(TABLE, !(1 << 2));
        r.set_u8(TABLE + 10 + 16, 4);
        age_voices(r, &Host, 1);
        assert_eq!(r.u32(TABLE), !(1 << 2));
        assert_eq!(r.u16(TABLE + 8), 65535);
        assert_eq!(r.u16(TABLE + 16), 65535);
        assert_eq!(r.u16(TABLE + 24), 300);
        assert_eq!(r.u16(TABLE + 32), 0);
    });
}

#[test]
fn a_voice_at_zero_waits_until_the_next_tick_for_a_priority_check() {
    fixture(0x490000, 0x20000, |r| {
        r.set_u32(AUDIO, TABLE);
        r.set_u32(TABLE, !1);
        r.set_u16(TABLE + 8, 8);
        r.set_u8(TABLE + 10, 4);
        age_voices(r, &Host, 8);
        assert_eq!(r.u16(TABLE + 8), 0);
        age_voices(r, &Host, 1);
        assert_eq!(r.u16(TABLE + 8), 300);
    });
}
