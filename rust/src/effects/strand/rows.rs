//! Two independent transverse walks taper from the head to the tail.
//! Refresh can affect later rows, including their shared repeat budget.
use super::{
    AMPLITUDE, COUNT, DAMAGE, Events, FLAGS, HEAD, HIDDEN, INTERVAL, KEEP_LIT, MARKED, MOTION,
    PERIODIC, RED_RATE, REGENERATE, REPEATS, RETIRE, RGB, ROW_BYTES, ROW_RGB, ROWS, SEGMENTS, TAIL,
    TIMER, VELOCITIES, World, endpoints,
};
use crate::{
    contacts::vector,
    geometry::{Vec3, guidance},
    records::Records,
};
use core::array::from_fn;

fn product(a: i32, b: i32) -> i32 {
    a.wrapping_mul(b) >> 12
}
fn jitter(a: i32, b: i32, envelope: i32) -> i32 {
    (a.wrapping_add(b) >> 4).wrapping_mul(envelope) >> 8
}

struct Walk {
    step: Vec3,
    start: [Vec3; 2],
}

impl Walk {
    fn new(unit: Vec3, magnitude: i32, count: i32, strength: i32) -> Self {
        let [x, y, z] = unit;
        let first = if x.wrapping_abs() < 0xcccc {
            [0, z.wrapping_neg(), y]
        } else if y.wrapping_abs() < 0xcccc {
            [z, 0, x.wrapping_neg()]
        } else if z.wrapping_abs() < 0xcccc {
            [y.wrapping_neg(), x, 0]
        } else {
            [0; 3]
        };
        let second = from_fn(|j| {
            let b = (j + 1) % 3;
            let c = (j + 2) % 3;
            product(unit[c], first[b] >> 4).wrapping_sub(product(unit[b], first[c] >> 4))
        });
        let start =
            [first, second].map(|axis| axis.map(|v| product(strength >> 7, v).wrapping_neg()));
        let span = (magnitude >> 4).checked_div(count).unwrap_or(0);
        let step = unit.map(|v| (v >> 4).wrapping_mul(span) >> 9);
        Self { step, start }
    }

    fn offset(&self, side: usize, choice: i32) -> Vec3 {
        self.start[side].map(|start| start.wrapping_sub(choice.wrapping_mul(start >> 1)))
    }
}

fn advance(r: Records<'_>, row: u32, elapsed: u32) {
    let point = r.u32(row);
    let velocity = r.u32(row + VELOCITIES);
    let count = r.u16(row + SEGMENTS) as i16;
    for i in 1..i32::from(count) {
        for j in 0..3 {
            let speed = i32::from(r.u16(velocity + 6 * i as u32 + 2 * j) as i16);
            let field = point + 12 * i as u32 + 4 * j;
            let motion = speed.wrapping_mul(elapsed as i32) >> 3;
            r.set_u32(field, r.u32(field).wrapping_add_signed(motion));
        }
    }
}

fn decrement(rate: u16, elapsed: u32) -> i32 {
    i32::from(rate).wrapping_mul(elapsed as i32) >> 8
}

fn fade(color: u8, decrement: i32) -> u8 {
    if decrement > i32::from(color) {
        0
    } else {
        color.wrapping_sub(decrement as u8)
    }
}

fn countdown(timer: u16, elapsed: u32) -> i16 {
    timer.wrapping_sub(elapsed as u16) as i16
}

fn admitted(flags: u16, draw: u32, contributes: bool) -> bool {
    (draw & 1 != 0 || flags & PERIODIC == 0) && (!contributes || flags & KEEP_LIT == 0)
}

fn consume(r: Records<'_>, key: u32, flags: u16) -> bool {
    let count = r.u8(key + REPEATS) as i8;
    if count > 0 {
        r.set_u8(key + REPEATS, (count - 1) as u8);
        if count == 1 {
            r.set_u16(key + FLAGS, (flags & !PERIODIC) | RETIRE);
            return false;
        }
    }
    true
}

impl<H: Events> World<'_, H> {
    pub(super) fn generate(&self, key: u32, row: u32) {
        let r = self.r;
        r.copy(key + RGB, row + ROW_RGB, 3);
        let damage = r.u16(key + DAMAGE);
        if damage as i16 > 0 {
            self.end_contact(key, HEAD, damage);
            self.end_contact(key, TAIL, r.u16(key + DAMAGE));
        }
        let first = r.u32(row);
        self.snap(key, r.u32(key + HEAD), first, None);
        let count = i32::from(r.u16(row + SEGMENTS) as i16);
        let last = first.wrapping_add_signed(12 * count);
        self.snap(key, r.u32(key + TAIL), last, Some(first));
        let mut position = vector(r, first);
        let end = vector(r, last);
        let (magnitude, unit) = guidance(from_fn(|i| end[i].wrapping_sub(position[i])));
        let walk = Walk::new(
            unit,
            magnitude,
            count,
            i32::from(r.u16(key + AMPLITUDE) as i16),
        );
        let mut left = [0i32; 3];
        let mut right = [0i32; 3];
        let mut envelope = 4096;
        let drop = 4096i32.checked_div(count).unwrap_or(0);
        let motion = i32::from(r.u16(key + MOTION) as i16);
        let velocity = r.u32(row + VELOCITIES);
        for i in 1..count {
            let a = walk.offset(0, (self.host.secondary() % 5) as i32);
            let b = walk.offset(1, (self.host.secondary() % 5) as i32);
            let forward = (self.host.secondary() % 3) as i32 + 1;
            for j in 0..3 {
                left[j] = left[j].wrapping_add(a[j]);
                right[j] = right[j].wrapping_add(b[j]);
                let delta = jitter(left[j], right[j], envelope);
                let point = position[j]
                    .wrapping_add(forward.wrapping_mul(walk.step[j]))
                    .wrapping_add(delta);
                r.set_u32(first + 12 * i as u32 + 4 * j as u32, point as u32);
                position[j] = position[j].wrapping_add(2i32.wrapping_mul(walk.step[j]));
                if motion != 0 {
                    r.set_u16(
                        velocity + 6 * i as u32 + 2 * j as u32,
                        product(delta >> 4, motion) as u16,
                    );
                }
            }
            envelope -= drop;
        }
    }

    fn regenerate(&self, key: u32, row: u32, contributes: bool) {
        let draw = self.host.primary();
        let flags = self.r.u16(key + FLAGS);
        if admitted(flags, draw, contributes) && consume(self.r, key, flags) {
            self.generate(key, row);
        }
    }

    pub(super) fn advance_strand(&self, key: u32, elapsed: u32) {
        let r = self.r;
        endpoints::detach(r, key, TAIL);
        endpoints::detach(r, key, HEAD);
        let flags = r.u16(key + FLAGS);
        if flags & HIDDEN != 0 {
            return;
        }
        let amounts = [0, 2, 4].map(|i| decrement(r.u16(key + RED_RATE + i), elapsed));
        if flags & PERIODIC != 0 {
            let mut timer = countdown(r.u16(key + TIMER), elapsed);
            if timer < 0 {
                timer = r.u16(key + INTERVAL) as i16;
                r.set_u16(key + FLAGS, flags | REGENERATE);
            }
            r.set_u16(key + TIMER, timer as u16);
        }
        let mut any = false;
        let mut i = 0;
        // A hit callback can replace the rows and their count mid-pass.
        while i < i32::from(r.u16(key + COUNT) as i16) {
            let row = r.u32(key + ROWS) + ROW_BYTES * i as u32;
            let mut contributes = false;
            for (j, amount) in amounts.into_iter().enumerate() {
                let field = row + ROW_RGB + j as u32;
                let color = r.u8(field);
                if color != 0 {
                    let next = fade(color, amount);
                    r.set_u8(field, next);
                    contributes |= amount != 0 && next != 0;
                }
            }
            // Sample surviving color before regeneration restores it.
            any |= contributes;
            if r.u16(key + FLAGS) & REGENERATE != 0 {
                self.regenerate(key, row, contributes);
            }
            if r.u16(key + MOTION) != 0 {
                advance(r, row, elapsed);
            }
            i += 1;
        }
        let mut flags = r.u16(key + FLAGS);
        if !any && flags & RETIRE != 0 {
            flags |= MARKED;
        }
        r.set_u16(key + FLAGS, flags & !REGENERATE);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn both_walks_keep_signed_rounding_and_the_same_forward_step() {
        let walk = Walk::new([65536, 0, 0], 65536, 4, 4096);
        assert_eq!(walk.step, [8192, 0, 0]);
        for i in 0..5 {
            assert_eq!(walk.offset(0, i), [0, 0, 512 - 256 * i]);
            assert_eq!(walk.offset(1, i), [0, 512 - 256 * i, 0]);
        }
        let walk = Walk::new([0, 65536, 0], 65536, 4, -128);
        assert_eq!(walk.offset(0, 0)[2], 16);
        assert_eq!(walk.offset(0, 4)[2], -16);
        assert_eq!(jitter(0, 511, 4096), 496);
        assert_eq!(jitter(0, -17, 2048), -16);
        assert_eq!(jitter(-1, 17, 4096), 16);
        assert_eq!(jitter(i32::MIN, 0, 4096), 0);
        assert_eq!(product(255 >> 4, 4096), 15);
        assert_eq!(product(-1 >> 4, 4096), -1);
        assert_eq!(product(32 >> 4, -1024), -1);
    }

    #[test]
    fn countdown_and_fade_wrap_before_the_signed_shift() {
        for value in 0..=u16::MAX {
            for ticks in [
                0,
                1,
                2,
                255,
                256,
                0x7fff,
                0x8000,
                0xffff,
                0x10000,
                0x10001,
                0x8000_0000,
                u32::MAX,
            ] {
                let expected = i64::from(value) - i64::from(ticks);
                assert_eq!(countdown(value, ticks), expected as i16);
                let wrapped = (i64::from(value) * i64::from(ticks)) as i32;
                assert_eq!(decrement(value, ticks), wrapped.div_euclid(256));
            }
        }
        for color in 1..=u8::MAX {
            for delta in [i32::MIN, -257, -1, 0, 1, 2, 127, 254, 255, 256, i32::MAX] {
                let next = (i64::from(color) - i64::from(delta)).max(0);
                assert_eq!(fade(color, delta), next as u8);
            }
        }
    }

    #[test]
    fn an_exhausted_repeat_only_skips_its_own_row() {
        for flags in 0..=u16::MAX {
            for draw in [0, 1, 2, 3, u32::MAX - 1, u32::MAX] {
                let veto = draw % 2 == 0 && flags & 2 != 0;
                assert_eq!(admitted(flags, draw, false), !veto);
                assert_eq!(admitted(flags, draw, true), !veto && flags & 0x2000 == 0);
            }
        }
        let key = 0x10000;
        fixture(key, 44, |r| {
            for flags in [0, 1, 2, 3, 0x8002, 0xa800, 0x7ffe, 0xffff] {
                for n in i8::MIN..=i8::MAX {
                    r.set_u8(key + REPEATS, n as u8);
                    r.set_u16(key + FLAGS, flags);
                    assert_eq!(consume(r, key, flags), n != 1);
                    assert_eq!(r.u8(key + REPEATS) as i8, n - i8::from(n > 0));
                    assert_eq!(
                        r.u16(key + FLAGS),
                        if n == 1 { (flags & 0xfffc) | 1 } else { flags }
                    );
                }
            }
            r.set_u8(key + REPEATS, 1);
            assert!(!consume(r, key, 0x8802));
            let flags = r.u16(key + FLAGS);
            assert!(admitted(flags, 2, false));
            assert!(consume(r, key, flags));
        });
    }
}
