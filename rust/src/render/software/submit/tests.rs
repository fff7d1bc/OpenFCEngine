use super::*;
use crate::{
    records::fixture,
    render::software::{FLOAT_HEIGHT, FLOAT_WIDTH, HEIGHT},
};

const TABLE: u32 = 0x530000;
const PACKETS: u32 = 0x540000;
const LINKS: u32 = 0x590000;
fn init(r: Records<'_>, wide: bool) {
    r.set_u8(RGB565, wide.into());
    r.set_u8(MULTIPLY + 4095, 99);
    let mut allocations = [(TABLE, 16000), (PACKETS, 5024 * 56), (LINKS, 1025 * 8)].into_iter();
    setup(
        r,
        |bytes| {
            let (key, expected) = allocations.next().unwrap();
            assert_eq!(bytes, expected);
            key
        },
        || {
            assert_eq!(r.u16(RED + 8190), if wide { 0xf800 } else { 0x7c00 });
            assert_eq!(r.u8(MULTIPLY + 4095), 99);
        },
    );
    assert!(allocations.next().is_none());
    assert_eq!(r.u32(CURSOR), PACKETS);
    assert_eq!(r.u32(RECIP), TABLE);
    assert_eq!(r.u32(TABLE), 0);
    for i in 1..4000 {
        assert_eq!(r.u32(TABLE + 4 * i), 0x40000000 / i);
    }
    assert_eq!(r.u32(LINKS), 0);
    for i in 1..=ENTRIES {
        assert_eq!(r.u32(LINKS + i * LINK), LINKS + (i - 1) * LINK);
        assert_eq!(r.u8(LINKS + i * LINK + COMMAND), 0);
    }
    for level in 0..128 {
        for colour in 0..32 {
            let expected = (level * colour / 32).min(31);
            let lane = 2 * (colour * 128 + level);
            assert_eq!(
                r.u16(RED + lane),
                ((expected << 10) << u32::from(wide)) as u16
            );
            assert_eq!(
                r.u16(GREEN + lane),
                ((expected << 5) << u32::from(wide)) as u16
            );
            assert_eq!(r.u16(BLUE + lane), expected as u16);
            assert_eq!(r.u8(MULTIPLY + level * 32 + colour), expected as u8);
        }
    }
}

#[test]
fn lookup_tables_preserve_all_three_lane_shifts() {
    for level in 0..256 {
        for colour in 0..32 {
            assert_eq!(intensity(level, colour), (level * colour / 32).min(31));
        }
    }
    for wide in [false, true] {
        fixture(0x480000, 0x120000, |r| init(r, wide));
    }
}

#[test]
fn original_grid_keeps_zero_late_and_signed_differences() {
    for base in (-256..=256).step_by(16) {
        for key in base..=base + 4096 {
            for shift in 1..16 {
                let expected = if key == 0 {
                    0
                } else {
                    1 + (key - base) as u32 / (1 << shift)
                };
                assert_eq!(bucket(key, base, shift), expected);
            }
        }
    }
}

fn list(r: Records<'_>, depths: &[i32]) {
    for (i, key) in depths.iter().enumerate() {
        let p = PACKETS + BYTES * i as u32;
        r.set_u32(p, *key as u32);
        r.set_u8(p + COMMAND, 0x23);
    }
    r.set_u32(CURSOR, PACKETS + BYTES * depths.len() as u32);
}
fn sequence(r: Records<'_>, mut p: u32, expected: &[u32]) {
    let mut drawn = 0;
    for _ in 0..(ENTRIES + 1) as usize + expected.len() {
        if p == 0 {
            break;
        }
        if r.u8(p + COMMAND) != 0 {
            assert_eq!(p, PACKETS + expected[drawn] * BYTES);
            drawn += 1;
        }
        p = r.u32(p);
    }
    assert_eq!(p, 0);
    assert_eq!(drawn, expected.len());
}

#[test]
fn reverse_insertion_preserves_ties_and_overlay_only_frames() {
    fixture(0x480000, 0x120000, |r| {
        init(r, true);
        for (depths, expected) in [
            (&[0, 0, 0][..], &[0, 1, 2][..]),
            (&[0, -8, 2, 3, 7, -8, 0], &[4, 2, 3, 1, 5, 0, 6]),
            (&[-0x400000, -0x400100, 0], &[1, 2]),
        ] {
            list(r, depths);
            let head = order(r, PACKETS, r.u32(CURSOR));
            sequence(r, head, expected);
            reset(r);
        }
    });
}

use std::cell::RefCell;
#[derive(Debug, PartialEq, Eq)]
enum Event {
    Capture(bool, u32),
    Lock,
    Draw,
    Unlock,
}
struct Monitor<'a> {
    r: Records<'a>,
    events: RefCell<Vec<Event>>,
    full: bool,
}
impl Display for Monitor<'_> {
    fn capture(&self, r: Records<'_>, full: bool) {
        assert_eq!(full, self.full);
        self.events
            .borrow_mut()
            .push(Event::Capture(full, r.u32(CURSOR)));
        if r.u32(CURSOR) != PACKETS {
            assert_eq!(r.u32(PACKETS), 12);
        }
    }
    fn lock(&self, _: Records<'_>) {
        assert_eq!(self.r.u32(CURSOR), PACKETS);
        self.r.set_u32(BACK_BITS, 0x550000);
        self.events.borrow_mut().push(Event::Lock);
    }
    fn draw(&self, r: Records<'_>, head: u32) {
        assert_eq!(r.u32(FRAME), 0x550000);
        assert_eq!((r.u32(WIDTH), r.u32(HEIGHT)), (640, 480));
        assert_eq!(r.u32(FLOAT_WIDTH), 640f32.to_bits());
        assert_eq!(r.u32(FLOAT_HEIGHT), 480f32.to_bits());
        sequence(r, head, &[2, 1, 0]);
        let origin = PACKETS + BYTES;
        let size = origin + BYTES;
        assert_eq!(r.u8(origin + COMMAND), 16);
        assert_eq!(r.u16(origin + XY), if self.full { 0 } else { 320 });
        assert_eq!(r.u8(size + COMMAND), 8);
        assert_eq!(r.u16(size + XY), if self.full { 640 } else { 320 });
        assert_eq!(r.u16(size + XY + 2), 480);
        self.events.borrow_mut().push(Event::Draw);
    }
    fn unlock(&self, _: Records<'_>) {
        self.r.set_u32(PLAYER_COUNT, 3);
        assert_eq!(self.r.u32(LINKS + LINK), PACKETS + BYTES * 2);
        self.events.borrow_mut().push(Event::Unlock);
    }
}
#[test]
fn capture_precedes_empty_check_and_unlock_precedes_reset() {
    fixture(0x480000, 0x120000, |r| {
        init(r, true);
        r.set_u32(MODES, 640);
        r.set_u32(MODES + 4, 480);
        r.set_u32(ROLE, 1);
        for full in [false, true] {
            let display = Monitor {
                r,
                events: RefCell::new(Vec::new()),
                full,
            };
            r.set_u8(SPLIT, u8::from(!full));
            r.set_u32(VIEW_INDEX, 1);
            r.set_u32(PLAYER_COUNT, 2);
            r.set_u32(CAMERA_INDEX, 1);
            packets(r, &display, full);
            list(r, &[12]);
            if full {
                packets(r, &display, true)
            } else {
                view(r, &display, 0)
            }
            assert_eq!(r.u32(VIEW_INDEX), if full { 1 } else { 2 });
            assert_eq!(r.u32(LINKS + LINK), LINKS);
            assert_eq!(
                display.events.into_inner(),
                [
                    Event::Capture(full, PACKETS),
                    Event::Capture(full, PACKETS + BYTES),
                    Event::Lock,
                    Event::Draw,
                    Event::Unlock
                ]
            );
        }
    });
}
