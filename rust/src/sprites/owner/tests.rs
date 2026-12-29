use super::*;
use crate::{
    pool,
    records::fixture,
    sprites::{COUNT, DEFINITIONS, GRID, POOL, STRIDE},
};
use core::cell::Cell;

const A: u32 = 0x500000;
const SOURCE: u32 = A + 256;
const ARENA: u32 = A + 512;
const NODE: u32 = A + 640;
const HEAD: u32 = A + 768;
const TABLE: u32 = A + 1024;

#[derive(Default)]
struct Host {
    drawn: Cell<u32>,
    freed: Cell<bool>,
}

impl Services for Host {
    fn allocate(&self, bytes: u32) -> u32 {
        assert_eq!(bytes, 152);
        A
    }
    fn release(&self, key: u32) {
        assert_eq!(key, A);
        assert!(!self.freed.replace(true));
    }
    fn draw(&self) -> u32 {
        let i = self.drawn.get();
        self.drawn.set(i + 1);
        [0x1234_5800, 0x3456_7321][i as usize]
    }
}

#[test]
fn negative_launch_angles_and_release_take_effect_once() {
    fixture(0x480000, 0xb0000, |r| {
        let host = Host::default();
        r.set_u32(ACTIVE, 350);
        r.set_u32(POOL, ARENA);
        r.set_u32(GRID, HEAD);
        r.set_u32(STRIDE, 2);
        r.set_u32(COUNT, 1);
        r.set_u32(DEFINITIONS, TABLE);
        r.set_u32(TABLE, TABLE + 4);
        r.set_u16(TABLE + 4, 0xfffd);
        r.set_u8(TABLE + 6, 3);
        pool::give_back(r, ARENA, NODE);
        r.set_u8(SOURCE + 22, 23);
        r.set_u8(SOURCE + 52, 0xfd);
        r.set_u16(SOURCE + 76, 5);
        r.set_u16(SOURCE + 78, (-1024i16) as u16);
        r.set_u16(SOURCE + 80, (-4096i16) as u16);
        r.set_u16(SOURCE + 86, 4);
        assert_eq!(Owner::create(r, SOURCE, &host), A);
        assert_eq!(r.u8(A + crate::effects::CUE), 23);
        assert_eq!(Owner::create(r, SOURCE, &host), 0);
        let owner = Owner::at(r, A);
        assert!(owner.start(&host));
        assert_eq!((owner.field(YAW), owner.field(YAW + 2)), (512, 801));
        assert_eq!(
            (r.u32(HEAD), r.u16(A + TIMER), r.u16(A + DURATION)),
            (NODE, 180, 180)
        );
        assert_eq!(host.drawn.get(), 2);
        r.set_u16(A + SPIN, 512);
        r.set_u16(A + SPIN + 2, 8192);
        Owner::update(r, A, 5);
        assert_eq!((owner.field(YAW), owner.field(YAW + 2)), (522, 801));
        r.set_u8(A + FLAGS, 8);
        Owner::update(r, A, 20);
        assert_eq!(owner.field(YAW), 522);
        owner.release(&host);
        assert!(host.freed.get());
        assert_eq!((r.u32(ACTIVE), r.u32(HEAD), r.u32(A + HANDLE)), (350, 0, 0));
    })
}

#[test]
fn negative_rates_and_extreme_sizes_truncate_like_the_stored_halfwords() {
    for size in i16::MIN..=i16::MAX {
        let value = i32::from(size);
        assert_eq!(diameter(value), if size < 40 { 80 } else { value * 2 });
        assert_eq!(
            i32::from(interval(value)),
            300i32.checked_div(value).unwrap_or(-1)
        );
        for draw in [0u32, 1, 4095, 4096, 0x76540abc, u32::MAX] {
            let expected = (-i64::from(size) * i64::from(draw % 4096)).div_euclid(4096);
            assert_eq!(angle(draw, value), expected as i32);
        }
    }
}

#[test]
fn shared_fade_drains_blue_first_and_stops_when_red_is_zero() {
    fixture(A, 0x10000, |r| {
        let owner = Owner::at(r, A);
        r.set_u16(A + FADE, 16);
        r.set_u16(A + RATE, 10 << 8);
        for (i, c) in [5, 7, 9].into_iter().enumerate() {
            r.set_u8(NODE + RED + i as u32, c);
        }
        let rgb = || [0, 1, 2].map(|i| r.u8(NODE + RED + i));
        owner.fade(NODE, 1, SHARED);
        assert_eq!(rgb(), [5, 7, 9]);
        owner.fade(NODE, 1, SHARED | TINT);
        assert_eq!(rgb(), [5, 6, 0]);
        owner.fade(NODE, 1, SHARED | TINT);
        assert_eq!(rgb(), [1, 0, 0]);
        r.set_u8(NODE + RED, 0);
        r.set_u8(NODE + RED + 2, 32);
        owner.fade(NODE, 1, SHARED | TINT);
        assert_eq!(rgb(), [0, 0, 32]);
    })
}

#[test]
fn fades_truncate_before_clamping_each_channel() {
    for duration in [i16::MIN, -1, 0, 1, 15, 16, 17, 257, i16::MAX].map(i32::from) {
        for delta in -255..=765 {
            let expected = if duration < 16 {
                0
            } else {
                (4096 * delta / duration) as i16
            };
            assert_eq!(rate(delta, duration), expected);
        }
    }
    for from in 0..=u8::MAX {
        for to in 0..=u8::MAX {
            for delta in [i32::MIN, -513, -20, -1, 0, 1, 20, 513, i32::MAX] {
                let sum = (i64::from(from) + i64::from(delta)) as i32;
                let crossed =
                    delta > 0 && sum >= i32::from(to) || delta < 0 && sum <= i32::from(to);
                assert_eq!(
                    approach(from, to, delta),
                    if crossed { to } else { sum as u8 }
                );
            }
        }
    }
}
