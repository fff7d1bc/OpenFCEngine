use super::*;
use crate::{contacts::packed, pool, records::fixture};

const HEAD: u32 = 0x500000;
const ARENA: u32 = HEAD + 128;
const A: u32 = ARENA + 32;
const B: u32 = A + 68;
const C: u32 = B + 68;

fn mission(f: impl FnOnce(Records<'_>)) {
    fixture(0x480000, 0xb0000, |r| {
        r.set_u32(POOL, ARENA);
        r.set_u32(GRID, HEAD);
        r.set_u32(STRIDE, 2);
        r.set_u32(0x4a28f8, 2);
        for node in [C, B, A] {
            pool::give_back(r, ARENA, node);
        }
        f(r);
    })
}

fn template() -> Template {
    Template {
        kind: -1,
        floor: -3,
        width: 64,
        height: 128,
        flags: 4,
        ..Template::default()
    }
}

#[test]
fn protected_head_hides_expired_flames_but_does_not_change_their_deadlines() {
    mission(|r| {
        r.set_u32(CLOCK, 10);
        let decal = template().create(r, -1);
        let flame = template().create(r, 20);
        let guard = Template {
            flags: 0x44,
            ..template()
        }
        .create(r, 1);
        assert_eq!([decal, flame, guard], [A, B, C]);
        r.set_u32(CLOCK, 30);
        assert_eq!(template().create(r, 1), 0);
        assert_eq!(r.u32(B + EXPIRY), 30);
        remove(r, guard);
        collect(r);
        assert_eq!(r.u32(HEAD), A);
        assert_eq!(template().create(r, 0), B);
        assert_eq!(r.u32(HEAD), B);
        place(r, B, [1 << 17, 0, 1 << 17], [0; 2], [1, 0, 0]);
        assert_eq!((r.u32(HEAD), r.u32(HEAD + 12)), (A, B));
        assert_eq!(r.u8(B + FLAGS), 12);
        collect(r);
        assert_eq!(r.u32(HEAD + 12), 0);
    })
}

#[test]
fn deadlines_and_size_selection_preserve_full_signed_width() {
    let ticks = [i32::MIN, -123, -1, 0, 1, 99, 100, i32::MAX];
    mission(|r| {
        for now in ticks {
            for length in ticks {
                r.set_u32(CLOCK, now as u32);
                let node = template().create(r, length);
                assert_ne!(node, 0);
                let expiry = if length < 0 {
                    length
                } else {
                    now.wrapping_add(length)
                };
                assert_eq!(r.u32(node + EXPIRY), expiry as u32);
                collect(r);
                if expiry >= 0 && now >= expiry {
                    assert_eq!(r.u32(HEAD), 0);
                } else {
                    assert_eq!(r.u32(HEAD), node);
                    remove(r, node);
                }
            }
        }
        let lengths = [
            i32::MIN,
            -65539,
            -33,
            -31,
            -1,
            0,
            1,
            31,
            33,
            0x20000,
            i32::MAX,
        ];
        let node = Template {
            flags: 0,
            ..template()
        }
        .create(r, -1);
        for width in lengths {
            for height in lengths {
                place(r, node, [17, -49, 48], [width, height], [0; 3]);
                let dx = (height / 2) >> 4;
                let dz = (width / 2) >> 4;
                for (i, (a, b)) in [(0, 0), (-dx, dz), (dx, dz), (dx, -dz), (-dx, -dz)]
                    .into_iter()
                    .enumerate()
                {
                    let point = packed(r, node + 24 + 8 * i as u32);
                    assert_eq!(point, [a + 1, -4, b + 3].map(|s| i32::from(s as i16)));
                }
            }
        }
    })
}

#[test]
fn bitmap_ids_and_missing_animations_do_not_consume_slots() {
    mission(|r| {
        let bank = HEAD + 512;
        r.set_u32(BITMAPS, bank);
        r.set_u32(bank, 2);
        r.set_u8(bank + 19, 7);
        let definition = HEAD + 640;
        r.set_u8(definition + 21, 6);
        r.set_u16(definition + 24, 64);
        r.set_u8(definition + 34, (-3i8) as u8);
        insert_permanent(r, definition);
        assert_eq!(r.u32(HEAD), 0);
        r.set_u8(definition + 21, 7);
        insert_permanent(r, definition);
        assert_eq!(r.u32(HEAD), A);
        assert_eq!(r.u16(A), 1);
        assert_eq!(template().spawn(r, 40).node, 0);
        let next = bank + 32;
        r.set_u32(COUNT, 1);
        r.set_u32(DEFINITIONS, next);
        r.set_u32(next, next + 4);
        r.set_u16(next + 4, 40);
        for frames in u8::MIN..=u8::MAX {
            r.set_u8(next + 6, frames);
            for interval in [-1, 75] {
                let request = Template {
                    interval,
                    ..Template::default()
                };
                let s = request.spawn(r, 40);
                assert_eq!(s.node, 0);
                assert_eq!(s.duration, i32::from(frames) * i32::from(interval));
            }
        }
        assert_eq!(r.u32(ARENA + 12), 2);
    })
}

#[test]
fn trail_threshold_applies_only_when_reacquiring_a_sprite() {
    mission(|r| {
        let leaf = HEAD + 512;
        for radius in i16::MIN..=40 {
            r.set_u16(leaf + 16, radius as u16);
            trail::update(r, leaf);
        }
        let node = template().create(r, -1);
        r.set_u32(leaf + 36, node);
        r.set_u16(leaf + 16, 3);
        r.set_u8(leaf + 21, 147);
        trail::update(r, leaf);
        assert_eq!((r.u8(node + RED), r.u16(node + 32)), (147, 6));
        trail::release(r, leaf);
        trail::release(r, leaf);
        assert_eq!(r.u32(ARENA + 12), 3);
    })
}

#[test]
fn negative_floor_selectors_include_an_absolute_height() {
    for s in i8::MIN..=i8::MAX {
        assert_eq!(
            floor(s),
            match s {
                -3 => None,
                0 | 1 => Some(-1 - i32::from(s)),
                _ => Some(i32::from(s) - 2),
            }
        );
    }
}
