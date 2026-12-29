//! A negative sprite key selects an animation by complement. Its
//! timing and crop are sampled before any billboard light callback.
use super::{
    BITMAPS, CLOCK, FLAGS, INTERVAL, RED, START,
    palette::{ANIMATIONS, FRAME_BYTES, GROUP_BYTES},
};
use crate::{
    geometry::sincos,
    records::Records,
    render::packet::{BLEND, COMMAND, FORMAT, PALETTE, PIXELS, Packet, SLOT},
};

const SHEETS: u8 = 11;
const FIRST_PAGE: u8 = 128;
const PAGES: u32 = 0x50e0d8;
const ANGLE: u32 = 36;
const WIDTH: u32 = 4;
const HEIGHT: u32 = 5;

fn index(elapsed: u32, interval: i16, count: u8) -> i32 {
    if interval == 0 || count == 0 {
        return 0;
    }
    // For INT_MIN / -1 the quotient wraps before the signed remainder.
    (elapsed as i32).wrapping_div(i32::from(interval)) % i32::from(count)
}

fn scale(value: i32, factor: i32, shift: u8) -> i32 {
    value.wrapping_mul(factor).wrapping_shr(shift.into())
}

fn command(flags: u8) -> u8 {
    if flags & 0x30 != 0 {
        0xbc
    } else if flags & 2 != 0 {
        0x8c
    } else {
        0x84
    }
}
pub(super) fn blend(flags: u8) -> u8 {
    if flags & 0x10 != 0 {
        2
    } else if flags & 0x20 != 0 {
        3
    } else {
        1
    }
}

fn slot(bank: u8) -> u8 {
    if bank < SHEETS {
        bank
    } else {
        bank.wrapping_sub(FIRST_PAGE - SHEETS)
    }
}

pub(super) struct Image {
    group: u32,
    frame: u32,
}

impl Image {
    pub(super) fn at(r: Records<'_>, node: u32) -> Self {
        let key = i32::from(r.u16(node) as i16);
        if key >= 0 {
            return Self {
                group: 0,
                frame: r.u32(BITMAPS) + 4 + 8 * key as u32,
            };
        }
        let group = r.u32(ANIMATIONS) + 4 + GROUP_BYTES * (!key as u32);
        let age = r.u32(CLOCK).wrapping_sub(r.u32(node + START));
        let i = index(age, r.u16(node + INTERVAL) as i16, r.u8(group));
        Self {
            group,
            frame: r.u32(group + 8).wrapping_add_signed(i * FRAME_BYTES as i32),
        }
    }

    pub(super) fn bind(&self, r: Records<'_>, packet: Packet, node: u32) {
        let flags = r.u8(node + FLAGS);
        r.set_u8(packet.0 + COMMAND, command(flags));
        r.set_u8(packet.0 + BLEND, blend(flags));
        let animated = self.group != 0;
        let bank = r.u8(self.frame + if animated { 6 } else { 4 });
        r.set_u8(packet.0 + SLOT, slot(bank));
        if bank < SHEETS {
            packet.sheet(r, bank.into());
        } else {
            r.set_u32(packet.0 + PIXELS, r.u32(PAGES + 4 * u32::from(bank)));
            r.set_u8(packet.0 + FORMAT, 7);
            r.set_u32(packet.0 + PALETTE, r.u32(self.group + 4));
        }
        for i in 0..3 {
            r.set_u8(packet.colour(0) + 1 + i, r.u8(node + RED + i));
        }
        let size = self.frame + if animated { WIDTH } else { 2 };
        packet.crop(
            r,
            [r.u8(self.frame), r.u8(self.frame + 1)],
            [r.u8(size), r.u8(size + 1)],
        );
    }

    pub(super) fn rectangle(&self, r: Records<'_>, packet: Packet, [center, size]: [[i16; 2]; 2]) {
        let [x, y] = center.map(i32::from);
        let [width, height] = size.map(i32::from);
        let [left, top, right, bottom] = if self.group == 0 {
            [x - width, y - height, x + width, y + height]
        } else {
            // Animated crops use projected width on both axes. Only
            // this unrotated case includes the two image bearings.
            let shift = r.u8(self.group + 1);
            let scaled = |field| scale(i32::from(r.u8(self.frame + field)), width, shift);
            let left = x + scaled(2) - (width >> 1);
            let top = y + scaled(3) - (width >> 1);
            [left, top, left + scaled(WIDTH), top + scaled(HEIGHT)]
        };
        for (i, p) in [[left, top], [right, top], [right, bottom], [left, bottom]]
            .into_iter()
            .enumerate()
        {
            packet.set_xy(r, i as u32, p);
        }
    }

    pub(super) fn rotated(
        &self,
        r: Records<'_>,
        packet: Packet,
        node: u32,
        [center, size]: [[i16; 2]; 2],
    ) {
        let (sin, cos) = sincos(r, r.u16(node + ANGLE));
        let [x, y] = center.map(i32::from);
        let [width, height] = if self.group == 0 {
            size.map(i32::from)
        } else {
            let shift = r.u8(self.group + 1);
            [WIDTH, HEIGHT].map(|field| {
                scale(
                    i32::from(r.u8(self.frame + field)),
                    i32::from(size[0]),
                    shift,
                ) >> 1
            })
        };
        let [dx, dy] = [cos, sin].map(|v| scale(width, v >> 4, 12));
        let [hx, hy] = [sin, cos].map(|v| scale(height, v >> 4, 12));
        for (i, [u, v]) in [[-1, -1], [1, -1], [1, 1], [-1, 1]].into_iter().enumerate() {
            packet.set_xy(r, i as u32, [x + u * dx - v * hx, y + u * dy + v * hy]);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn interval_and_both_divisions_observe_the_wrapped_clock() {
        let ticks = [i32::MIN, -123, -1, 0, 1, 99, 100, i32::MAX];
        for now in ticks {
            for then in ticks {
                let elapsed = now.wrapping_sub(then);
                for interval in [i16::MIN, -13, -1, 0, 1, 17, i16::MAX] {
                    let quotient = i64::from(elapsed)
                        .checked_div(i64::from(interval))
                        .unwrap_or(0) as i32;
                    for count in 0..=u8::MAX {
                        let expect = quotient.checked_rem(i32::from(count)).unwrap_or(0);
                        assert_eq!(index(elapsed as u32, interval, count), expect);
                    }
                }
            }
        }
        assert_eq!(index(19, -4, 3), -1);
        assert_eq!(index(0x80000000, -1, 3), -2);
    }

    #[test]
    fn fixed_products_narrow_before_the_masked_shift_and_second_halving() {
        let values = [
            i32::MIN,
            -131073,
            -65537,
            -17,
            -1,
            0,
            3,
            16,
            65535,
            131072,
            i32::MAX,
        ];
        for a in values {
            for b in values {
                for shift in 0..=u8::MAX {
                    let floor = |x: i32, y: i32| {
                        let word = (i64::from(x) * i64::from(y)) as i32;
                        i64::from(word).div_euclid(1i64 << (shift % 32)) as i32
                    };
                    assert_eq!(scale(a, b, shift), floor(a, b));
                    let size = i32::from(b as u8);
                    let width = i32::from(a as i16);
                    assert_eq!(
                        scale(size, width, shift) >> 1,
                        floor(size, width).div_euclid(2)
                    );
                }
            }
        }
    }

    #[test]
    fn packet_codes_and_slot_cover_all_input_bytes() {
        for i in 0..=u8::MAX {
            let mode = usize::from((i >> 4) & 3);
            assert_eq!(
                command(i),
                if i & 2 != 0 && mode == 0 {
                    0x8c
                } else {
                    [0x84, 0xbc, 0xbc, 0xbc][mode]
                }
            );
            assert_eq!(blend(i), [1, 2, 3, 2][mode]);
            assert_eq!(slot(i), if i <= 10 { i } else { i.wrapping_sub(117) });
        }
    }
}
