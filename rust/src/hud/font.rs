//! Measure native advances first and scale the result once. For
//! drawing, transform the pen origin only. Glyphs advance in pixels.
use super::{BLEND, FORMAT, PALETTE, PENDING, PIXELS, RADIO_FRAME, Records, SLOT, half, start};
use core::fmt::{self, Write};

pub(crate) const FONTS: u32 = 0x4a1fd8;
pub(crate) const COUNT: u32 = 0x4a28c0;
pub(crate) const SOURCE: u32 = 24;
pub(crate) const STRIDE: u32 = 284;
use crate::render::software::REQUEST as DISPLAY;
use crate::render::{INKS, RGB565};
const PALETTES: u32 = 0x4a1d50;
const INDEX: u32 = 0x4a1fd0;
const ACTIVE: u32 = 0x4a28b8;
const COLOURS: u32 = 0x4a28bc;
const GLYPH: u32 = 11;
const COLOUR_TABLE: [[u8; 3]; 20] = [
    [0, 0, 0],
    [31, 10, 10],
    [10, 31, 10],
    [10, 10, 31],
    [16, 16, 16],
    [31, 0, 0],
    [0, 31, 0],
    [0, 0, 31],
    [31, 31, 31],
    [31, 31, 0],
    [31, 0, 31],
    [0, 31, 31],
    [24, 16, 0],
    [20, 0, 20],
    [0, 20, 20],
    [19, 25, 25],
    [11, 23, 31],
    [31, 31, 31],
    [31, 31, 31],
    [31, 31, 31],
];

fn palette(rgb: [u8; 3], wide: bool) -> [u16; 16] {
    let low = if wide { 0x20 } else { 0x8000 };
    core::array::from_fn(|i| {
        if i == 0 {
            return 0;
        }
        let scale = i as u32 + 1;
        let [red, green, blue] = rgb.map(|c| (u32::from(c) * scale) >> 4);
        let shift = 5 + u32::from(wide);
        let value = (red << (shift + 5)) | (green << shift) | blue;
        (value | if scale < 8 { low } else { 0 }) as u16
    })
}

pub fn reset(r: Records<'_>) {
    for key in [RADIO_FRAME, ACTIVE, COLOURS, COUNT, PENDING] {
        r.set_u32(key, 0);
    }
    for (i, rgb) in COLOUR_TABLE.into_iter().enumerate() {
        let base = PALETTES + 32 * i as u32;
        for (j, pixel) in palette(rgb, r.u8(RGB565) != 0).into_iter().enumerate() {
            r.set_u16(base + 2 * j as u32, pixel);
        }
        r.set_u32(COLOURS, i as u32 + 1);
    }
}

fn select(r: Records<'_>, index: u32) {
    if (index as i32) < r.u32(COUNT) as i32 {
        r.set_u32(INDEX, index);
        r.set_u32(ACTIVE, FONTS + STRIDE * index);
    }
}
pub fn select_mode(r: Records<'_>) {
    let slots = [0, 0, 1, 1, 2, 3, 4, 5, 5, 6, 6];
    select(r, slots.get(r.u32(DISPLAY) as usize).copied().unwrap_or(2))
}

pub fn register(r: Records<'_>, resource: u32) {
    let count = r.u32(COUNT);
    if count as i32 >= 8 {
        return;
    }
    let font = FONTS.wrapping_add(count.wrapping_mul(STRIDE));
    let data = r.u32(resource);
    let image = data + r.u32(data + 28);
    r.set_u32(font + SOURCE, resource);
    for i in 0..2 {
        r.set_u16(font + 2 + 2 * i, r.u8(data + 18 + i) as i8 as u16);
    }
    r.set_u16(font + 6, 0);
    let length = r.u16(data + 10);
    r.set_u32(font + 20, image);
    r.set_u16(font + 12, length);
    let mut glyph = data + r.u32(data + 20);
    r.set_u32(font + 16, glyph);
    r.set_u16(font + 8, 0);
    r.set_u16(font + 10, 0);
    // Duplicate character codes keep the last record. The running
    // sum is a signed halfword by the time the mean is taken.
    let mut i = 0;
    while i < half(r, font + 12) {
        r.set_u8(font + 28 + u32::from(r.u8(glyph)), i as u8);
        r.set_u16(
            font + 10,
            r.u16(font + 10).wrapping_add(r.u8(glyph + 2).into()),
        );
        let width = i32::from(r.u8(glyph + 2));
        let height = i32::from(r.u8(glyph + 3));
        if width > half(r, font + 8) {
            r.set_u16(font + 8, width as u16);
        }
        if height > half(r, font + 6) {
            r.set_u16(font + 6, height as u16);
        }
        i += 1;
        glyph += GLYPH;
    }
    let mean = half(r, font + 10)
        .checked_div(half(r, font + 12))
        .unwrap_or(0);
    r.set_u16(font + 10, mean as u16);
    let depth = || if r.u8(image) == 0x44 { 1 } else { 4 };
    r.set_u16(font, depth() as u16);
    let row = depth() * half(r, image + 4);
    r.set_u16(font + 14, (((row + 31) >> 3) & !3) as u16);
    let count = r.u32(COUNT).wrapping_add(1);
    r.set_u32(COUNT, count);
    if count == 1 {
        select(r, 0);
    }
}

fn origin(v: i32, mode: u32, vertical: bool) -> i32 {
    let half = v >> 1;
    let (value, bias) = match mode {
        1 => ((v.wrapping_mul(2).wrapping_add(half)) >> 1, 0),
        2 => (v.wrapping_add(half), 0),
        3 => (v.wrapping_mul(8) / 5, 0),
        4 => (v.wrapping_mul(2), 0),
        5 => (v.wrapping_mul(2).wrapping_add(half), 4),
        6 => (v.wrapping_mul(3), 6),
        7 => (v.wrapping_mul(16) / 5, 6),
        8 => (v.wrapping_mul(4).wrapping_sub(half), 7),
        9 => (v.wrapping_mul(4), 8),
        10 => (v.wrapping_mul(4).wrapping_add(v & !1), 10),
        _ => (v, 0),
    };
    value.wrapping_add(if vertical { bias } else { 0 })
}

fn width(n: i32, mode: u32) -> i32 {
    let high = |v: i32, m: u32| ((i64::from(v) * i64::from(m as i32)) >> 32) as i32;
    let adjust = |v: i32| v + i32::from(v < 0);
    match mode {
        0 => n.wrapping_mul(2),
        1 => adjust(high(n.wrapping_mul(16), 0x66666667) >> 2),
        2 => n.wrapping_add(adjust(high(n, 0x55555556))),
        3 => n.wrapping_add(n / 4),
        5 => n.wrapping_add(adjust(high(n, 0x99999999) >> 1)),
        6 => n.wrapping_add(adjust(high(n, 0x55555555).wrapping_sub(n) >> 1)),
        7 => n.wrapping_mul(5) / 8,
        8 => {
            let four = n.wrapping_mul(4);
            adjust(high(four, 0x92492493).wrapping_add(four) >> 2)
        }
        9 => n >> 1,
        10 => adjust(high(n.wrapping_mul(2), 0x66666667) >> 1),
        _ => n,
    }
}

fn glyph(r: Records<'_>, font: u32, code: u8) -> u32 {
    r.u32(font + 16) + GLYPH * u32::from(r.u8(font + 28 + u32::from(code)))
}

fn draw_glyph(r: Records<'_>, code: u8, x: i32, y: i32, ink: u16) -> i32 {
    let packet = start(r, 0x8e);
    let key = glyph(r, r.u32(ACTIVE), code);
    let bearing = |offset| i32::from(r.u8(key + offset) as i8);
    r.set_u8(packet.0 + BLEND, 1);
    packet.set_xy(
        r,
        0,
        [x.wrapping_add(bearing(9)), y.wrapping_add(bearing(10))],
    );
    for (i, field) in [4, 6, 2, 3].into_iter().enumerate() {
        r.set_u8(packet.uv(0) + i as u32, r.u8(key + field));
    }
    r.set_u8(packet.0 + FORMAT, r.u8(r.u32(ACTIVE)).wrapping_sub(1));
    let image = r.u32(r.u32(ACTIVE) + 20);
    let index = u32::from(ink);
    r.set_u8(packet.0 + SLOT, 13);
    r.set_u32(packet.0 + PIXELS, image + 16);
    r.set_u32(packet.0 + PALETTE, PALETTES + 32 * index);
    r.set_u16(packet.colour(0) + 2, r.u16(INKS + 2 * index));
    bearing(8)
}

pub enum Label {
    Record(u32),
    Number([u8; 32]),
}

impl Label {
    /// A signed pair is the longest counter, at most 23 characters.
    pub fn format(args: fmt::Arguments<'_>) -> Self {
        struct Digits<'a>(&'a mut [u8]);
        impl Write for Digits<'_> {
            fn write_str(&mut self, part: &str) -> fmt::Result {
                let (target, tail) = core::mem::take(&mut self.0)
                    .split_at_mut_checked(part.len())
                    .ok_or(fmt::Error)?;
                target.copy_from_slice(part.as_bytes());
                self.0 = tail;
                Ok(())
            }
        }
        let mut bytes = [0; 32];
        let _ = Digits(&mut bytes[..31]).write_fmt(args);
        Self::Number(bytes)
    }

    fn codes(&self, r: Records<'_>) -> impl Iterator<Item = u8> {
        (0u32..)
            .map(move |i| match self {
                Self::Record(key) => r.u8(*key + i),
                Self::Number(bytes) => bytes[i as usize],
            })
            .take_while(|&code| code != 0)
    }

    pub fn width(&self, r: Records<'_>) -> i32 {
        let font = r.u32(ACTIVE);
        let advances = if font == 0 {
            0
        } else {
            self.codes(r)
                .filter(|code| (*code as i8) >= 32)
                .map(|code| i32::from(r.u8(glyph(r, font, code) + 8) as i8))
                .fold(0, i32::wrapping_add)
        };
        width(advances, r.u32(DISPLAY))
    }

    pub fn draw(&self, r: Records<'_>, [x, y]: [i32; 2], mut ink: u16) {
        if r.u32(ACTIVE) == 0 {
            return;
        }
        let mode = r.u32(DISPLAY);
        let mut x = origin(x, mode, false);
        let y = origin(y, mode, true);
        for code in self.codes(r) {
            if (10..32).contains(&code) {
                ink = u16::from(code - 10);
            } else {
                x = x.wrapping_add(draw_glyph(r, code, x, y, ink));
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    #[test]
    fn both_palettes_keep_the_low_six_steps_flagged() {
        let a = palette([31; 3], false);
        let b = palette([31; 3], true);
        assert_eq!((a[0], b[0], a[15], b[15]), (0, 0, 0x7fff, 0xffdf));
        for i in 1..16 {
            assert_eq!(a[i] & 0x8000 != 0, i <= 6);
            assert_eq!(b[i] & 0x20 != 0, i <= 6);
        }
        let black = palette([0; 3], false);
        assert_eq!((black[6], black[7], black[15]), (0x8000, 0, 0));
    }
    #[test]
    fn each_mode_rounds_negative_coordinates_and_wide_advances_separately() {
        let x = [-37, -47, -56, -59, -74, -93, -111, -118, -129, -148, -186];
        let y = [-37, -47, -56, -59, -74, -89, -105, -112, -122, -140, -176];
        let advances = [-74, -59, -49, -46, -37, -30, -25, -23, -21, -19, -14];
        for i in 0..11 {
            assert_eq!(origin(-37, i as u32, false), x[i]);
            assert_eq!(origin(-37, i as u32, true), y[i]);
            assert_eq!(width(-37, i as u32), advances[i]);
        }
        assert_eq!((width(37, 9), width(37, 99)), (18, 37));
        assert_eq!(origin(0x70001234, 7, true), 14918);
        assert_eq!(width(0x70001234, 1), 7456);
        assert_eq!(width(0x70001234, 8), -153389026);
        assert_eq!(width(0x70001234, 10), -107372318);
    }
    #[test]
    fn repeated_glyph_uses_the_last_advance_and_skips_ink_bytes() {
        fixture(0x480000, 0xa0000, |r| {
            reset(r);
            let data = 0x500100;
            r.set_u32(0x500000, data);
            r.set_u16(data + 10, 2);
            r.set_u32(data + 20, 64);
            r.set_u32(data + 28, 256);
            for (p, n) in [(data + 64, 3), (data + 75, 7)] {
                r.set_u8(p, b'A');
                r.set_u8(p + 2, n);
                r.set_u8(p + 8, n);
            }
            register(r, 0x500000);
            select_mode(r);
            assert_eq!(r.u16(FONTS + 10), 5);
            r.write_bytes(0x500300, b"A\x0cA\0");
            assert_eq!(Label::Record(0x500300).width(r), 28);
        });
    }
}
