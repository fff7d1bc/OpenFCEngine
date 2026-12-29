//! Select the last image format in the chunk stream and install its
//! indexed surface. Malformed trailing data can still leave a selected
//! bitmap for software. Only a complete, verified PX16 can supply HD.
use super::{BANK, HEADER, NEUTRAL, PIXELS, ROW, ROWS, Records, SHEETS, SIDE, level};
use crate::render::RGB565;

const CCB: u32 = u32::from_be_bytes(*b"CCB ");
const LOOKUP: u32 = u32::from_be_bytes(*b"LkUp");
const PDAT: u32 = u32::from_be_bytes(*b"PDAT");
const PIX4: u32 = u32::from_be_bytes(*b"PIX4");
const PX16: u32 = u32::from_be_bytes(*b"PX16");
const PLUT: u32 = u32::from_be_bytes(*b"PLUT");

#[derive(Default, Clone, Copy)]
struct Part {
    offset: u32,
    bytes: u32,
}
#[derive(Default)]
struct Bitmap {
    descriptor: Part,
    pixels: Part,
    palette: Part,
    lookup: u32,
    format: u32,
    complete: bool,
}
impl Bitmap {
    fn directory(size: u32, word: impl Fn(u32) -> u32) -> Self {
        let mut b = Self::default();
        let mut at = 0;
        while size - at >= 8 {
            let bytes = word(at + 4);
            if !(8..=size - at).contains(&bytes) {
                break;
            }
            let part = Part {
                offset: at + 8,
                bytes: bytes - 8,
            };
            match word(at) {
                CCB => b.descriptor = part,
                LOOKUP => b.lookup = part.offset,
                tag @ (PDAT | PIX4 | PX16) => {
                    b.format = tag;
                    b.pixels = part;
                }
                PLUT => b.palette = part,
                _ => {}
            }
            at += bytes;
        }
        b.complete = at == size;
        b
    }
}

// Level 32 retains each original five-bit intensity. Marker bit 15
// occupies the low green bit in all sixty-four RGB565 rows.
fn lit(rgb: u16, level: u16, rgb565: bool) -> u16 {
    let channel = |shift: u32| ((((rgb >> shift) & 31) * level + 16) >> 5).min(31);
    let high = (channel(10) << 5) | channel(5);
    let marked = rgb & 0x8000;
    let packed = if rgb565 {
        (high << 6) | (marked >> 10)
    } else {
        (high << 5) | marked
    };
    packed | channel(0)
}
fn channels(rgb: u16) -> [u16; 3] {
    [10, 5, 0].map(|shift| (rgb >> shift) & 31)
}
fn squared(rgb: u16) -> [u16; 3] {
    channels(rgb).map(|v| v * v)
}
fn range(rgb: u16) -> u32 {
    let [r, g, b] = channels(rgb);
    u32::from((5 * (r + g + b) + g) >> 1) + if rgb & 0x8000 != 0 { 512 } else { 0 }
}
fn index(rgb: u16, table: &[[u16; 3]; SIDE], first: u8, last: u8) -> u8 {
    // Preserve the first equal candidate, and 255 for an empty range.
    let [r, g, b] = squared(rgb);
    let mut best = 255;
    let mut minimum = u16::MAX;
    for i in first..=last {
        let [red, green, blue] = table[usize::from(i)];
        let mut distance = r.abs_diff(red);
        if distance >= minimum {
            continue;
        }
        distance += g.abs_diff(green);
        if distance >= minimum {
            continue;
        }
        distance += b.abs_diff(blue);
        if distance < minimum {
            best = i;
            minimum = distance;
            if distance == 0 {
                break;
            }
        }
    }
    best
}
fn quantize(r: Records<'_>, src: u32, pixels: u32, palette: u32, lookup: u32) {
    let table = core::array::from_fn(|i| squared(r.u16(palette + 2 * i as u32)));
    for i in 0..PIXELS as u32 {
        let rgb = r.u16(src + 2 * i);
        let value = if rgb == 0 {
            0
        } else {
            let key = lookup + range(rgb);
            index(rgb, &table, r.u8(key), r.u8(key + 256))
        };
        r.set_u8(pixels + i, value);
    }
}

#[derive(Clone, Copy)]
pub struct Upload {
    pub slot: u32,
    pub bank: u32,
    pub asset: u32,
    pub size: u32,
    pub descriptor: u32,
}
impl Upload {
    pub fn bounded(self) -> bool {
        let Self {
            slot,
            bank,
            asset,
            size,
            ..
        } = self;
        slot < SHEETS as u32
            && (2 * PIXELS as u32..=1024 * 1024).contains(&size)
            && (0x10000000..=0x7effffff - BANK as u32).contains(&bank)
            && (0x10000000..=0x7effffff - size).contains(&asset)
            && (asset >= bank + BANK as u32 || bank >= asset + size)
    }
    pub fn matches(self, image: &[u8]) -> bool {
        let pixels = self.bank + HEADER as u32;
        let palette = pixels + PIXELS as u32;
        image.len() == BANK
            && u32::from(half(image, 36)) == self.slot
            && image[38] & 15 == 7
            && word(image, 40) == pixels
            && word(image, 44) == palette + NEUTRAL as u32
            && word(image, 48) == palette
    }
    pub(super) fn original<'a>(self, image: &[u8], data: &'a [u8]) -> Option<&'a [u8]> {
        if !self.bounded() || !self.matches(image) || data.len() != self.size as usize {
            return None;
        }
        let b = Bitmap::directory(self.size, |offset| word(data, offset as usize));
        if !b.complete
            || b.descriptor.bytes < HEADER as u32 + 4
            || b.format != PX16
            || b.pixels.bytes != 2 * PIXELS as u32
            || b.palette.bytes < 12 + ROW as u32
        {
            return None;
        }
        let ccb = b.descriptor.offset as usize + 4;
        if self.descriptor != self.asset + ccb as u32
            || word(data, ccb + 40) != self.asset + b.pixels.offset
            || word(data, ccb + 44) != self.asset + b.palette.offset + 4
        {
            return None;
        }
        let palette = &image[HEADER + PIXELS..];
        for i in 0..SIDE {
            let colour = half(data, b.palette.offset as usize + 12 + 2 * i);
            for level in 0..ROWS {
                if half(palette, level * ROW + 2 * i) != lit(colour, level as u16, true) {
                    return None;
                }
            }
        }
        let start = b.pixels.offset as usize;
        Some(&data[start..start + 2 * PIXELS])
    }
}
fn half(bytes: &[u8], at: usize) -> u16 {
    u16::from_le_bytes(bytes[at..at + 2].try_into().unwrap())
}
fn word(bytes: &[u8], at: usize) -> u32 {
    u32::from_le_bytes(bytes[at..at + 4].try_into().unwrap())
}

/// Publish the bank address before parsing. The loader owns the
/// descriptor and releases it after the optional original-page snapshot.
pub fn install(r: Records<'_>, slot: u32, bank: u32, asset: u32, size: u32) -> Option<Upload> {
    r.set_u32(level::SHEETS.wrapping_add(slot.wrapping_mul(4)), bank);
    if !r.readable(asset, size as usize) {
        return None;
    }
    let b = Bitmap::directory(size, |offset| r.u32(asset + offset));
    if b.descriptor.offset == 0 || b.pixels.offset == 0 || b.palette.offset == 0 {
        return None;
    }
    let descriptor = asset + b.descriptor.offset + 4;
    let src = asset + b.pixels.offset;
    let palette = asset + b.palette.offset + 12;
    let lookup = if b.lookup == 0 { 0 } else { asset + b.lookup };
    if !r.readable(descriptor, HEADER)
        || !r.readable(palette, ROW)
        || !r.readable(src, if b.format == PX16 { 2 * PIXELS } else { PIXELS })
        || !r.readable(bank, BANK)
    {
        return None;
    }
    r.set_u32(descriptor + 40, src);
    r.set_u32(descriptor + 44, palette - 8);
    r.copy(descriptor, bank, HEADER);
    let pixels = bank + HEADER as u32;
    let rows = pixels + PIXELS as u32;
    r.set_u32(bank + 40, pixels);
    r.set_u16(bank + 36, slot as u16);
    r.set_u32(bank + 48, rows);
    if b.format == PX16 {
        quantize(r, src, pixels, palette, lookup);
    } else {
        r.copy(src, pixels, PIXELS);
    }
    r.set_u32(bank + 44, rows + NEUTRAL as u32);
    let rgb565 = r.u8(RGB565) != 0;
    for level in 0..ROWS as u32 {
        for i in 0..SIDE as u32 {
            let colour = r.u16(palette + 2 * i);
            r.set_u16(
                rows + level * ROW as u32 + 2 * i,
                lit(colour, level as u16, rgb565),
            );
        }
    }
    (b.format == PX16 && rgb565).then_some(Upload {
        slot,
        bank,
        asset,
        size,
        descriptor,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn first_tie_empty_range_and_brightness_halves() {
        let mut table = [[0; 3]; SIDE];
        table[5] = squared(0x4210);
        table[6] = table[5];
        assert_eq!(index(0x4210, &table, 3, 7), 5);
        assert_eq!(index(0xffff, &table, 9, 8), 255);
        assert_eq!(range(0x7fff), 248);
        assert_eq!(range(0xffff), 760);
        for c in 0..=u16::MAX {
            assert_eq!(lit(c, 32, false), c);
            assert_eq!(
                lit(c, 32, true),
                ((c & 0x7fe0) << 1) | ((c & 0x8000) >> 10) | (c & 31)
            );
        }
    }
}
