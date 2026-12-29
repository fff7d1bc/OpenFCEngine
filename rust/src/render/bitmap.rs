//! Menu atlas members are complete PC bitmap files placed back to back.
//! Each member has its own two headers, padded bottom-up rows and trailer.
use super::{
    RGB565,
    surface::{Layout, Storage, Surface},
};
use crate::records::Records;
use alloc::vec::Vec;
#[cfg(test)]
mod tests;

const ORIGIN: usize = 14 + 40;
const RECORD: usize = 44;
const SURFACE: u32 = 12;
pub(crate) const WIDTH: u32 = 24;
pub(crate) const HEIGHT: u32 = 28;
const PITCH: u32 = 32;
const DEPTH: u32 = 36;

pub(crate) fn bitmap_path(path: &[u8]) -> bool {
    // The first dot wins and the extension is case-sensitive.
    path.iter()
        .position(|&b| b == b'.')
        .is_some_and(|i| &path[i + 1..] == b"bmp")
}

pub(crate) trait Reader {
    fn read(&mut self, out: &mut [u8]) -> bool;
    fn remaining(&mut self) -> Option<u64>;

    fn skip(&mut self, mut count: u32) -> bool {
        // Read rather than seek so a short final trailer still fails.
        let mut scratch = [0; 1024];
        while count != 0 {
            let n = count.min(scratch.len() as u32);
            if !self.read(&mut scratch[..n as usize]) {
                return false;
            }
            count -= n;
        }
        true
    }
}

#[derive(Clone, Copy)]
struct Member {
    layout: Layout,
    bits: u16,
    row: u32,
    pad: u32,
    trailer: u32,
    compression: u32,
}

impl Member {
    fn header(file: &mut impl Reader) -> Option<Self> {
        let mut bytes = [0; ORIGIN];
        if !file.read(&mut bytes) {
            return None;
        }
        let word = |i: usize| u32::from_le_bytes(bytes[i..i + 4].try_into().unwrap());
        if word(10) != ORIGIN as u32 {
            return None;
        }
        let layout = Layout::new(word(18) as i32, word(22) as i32)?;
        let bits = word(28) as u16;
        // The PC reader drops partial bytes first, even for an unsupported depth.
        let row = layout.width as u32 * u32::from(bits / 8);
        let pad = row.wrapping_neg() & 3;
        let payload = (row + pad).checked_mul(layout.height as u32)?;
        let trailer = word(2).checked_sub(ORIGIN as u32)?.checked_sub(payload)?;
        Some(Self {
            layout,
            bits,
            row,
            pad,
            trailer,
            compression: word(30),
        })
    }

    fn decode(self, r: Records<'_>, file: &mut impl Reader, dst: Surface, rgb565: bool) -> bool {
        let Layout { width, height, .. } = self.layout;
        if self.compression != 0
            || dst.layout.width != width
            || dst.layout.height != height
            || dst.layout.pitch < 2 * width as u32
        {
            return false;
        }
        let draw = matches!(self.bits, 16 | 24);
        let mut row = Vec::new();
        if draw {
            if row.try_reserve_exact(self.row as usize).is_err() {
                return false;
            }
            row.resize(self.row as usize, 0);
        }
        for y in (0..height as u32).rev() {
            if draw {
                if !file.read(&mut row) {
                    return false;
                }
                let mut out = 0;
                for x in 0..width as usize {
                    let pixel = if self.bits == 24 {
                        bgr(row[3 * x], row[3 * x + 1], row[3 * x + 2], rgb565)
                    } else {
                        let p = u16::from_le_bytes([row[2 * x], row[2 * x + 1]]);
                        if rgb565 { promote(p) } else { p }
                    };
                    // A 24-bit row contracts from the left. The output
                    // never overtakes the next unread input pixel.
                    row[out..out + 2].copy_from_slice(&pixel.to_le_bytes());
                    out += 2;
                }
                r.write_bytes(dst.row(y), &row[..out]);
            } else if !file.skip(self.row) {
                return false;
            }
            if !file.skip(self.pad) {
                return false;
            }
        }
        file.skip(self.trailer)
    }
}

/// Only a 24-bit source contributes the sixth green bit.
fn bgr(blue: u8, green: u8, red: u8, wide: bool) -> u16 {
    let [b, g, r] = [blue, green, red].map(u16::from);
    let rg = if wide {
        ((r & 248) << 8) | ((g & 252) << 3)
    } else {
        ((r & 248) << 7) | ((g & 248) << 2)
    };
    rg | (b >> 3)
}
fn promote(pixel: u16) -> u16 {
    ((pixel & 0x7fe0) << 1) | (pixel & 31)
}

pub(crate) fn load(r: Records<'_>, file: &mut impl Reader, storage: &impl Storage) -> u32 {
    let Some(member) = Member::header(file) else {
        return 0;
    };
    let layout = member.layout;
    let base = storage.allocate(layout.bytes());
    if base == 0 {
        return 0;
    }
    r.clear(base, layout.bytes() as usize);
    let mut image = 0;
    if member.decode(r, file, Surface { base, layout }, r.u8(RGB565) != 0) {
        image = storage.allocate(RECORD as u32);
    }
    if image == 0 {
        storage.release(base);
        return 0;
    }
    r.clear(image, RECORD);
    r.set_u32(image + SURFACE, base);
    r.set_u32(image + WIDTH, layout.width as u32);
    r.set_u32(image + HEIGHT, layout.height as u32);
    r.set_u32(image + PITCH, layout.pitch);
    r.set_u32(image + DEPTH, 16);
    image
}

pub(crate) fn release(r: Records<'_>, image: u32, storage: &impl Storage) {
    if image != 0 {
        storage.release(r.u32(image + SURFACE));
        storage.release(image);
    }
}

pub(crate) fn free_list(r: Records<'_>, list: u32, storage: &impl Storage) {
    if list == 0 {
        return;
    }
    let table = r.u32(list + 4);
    for i in 0..r.u32(list) {
        release(r, r.u32(table + 4 * i), storage);
    }
    storage.release(table);
    storage.release(list);
}

pub(crate) fn load_list(r: Records<'_>, file: &mut impl Reader, storage: &impl Storage) -> u32 {
    let mut bytes = [0; 4];
    if !file.read(&mut bytes) {
        return 0;
    }
    let count = u32::from_le_bytes(bytes);
    let Some(size) = count.checked_mul(4) else {
        return 0;
    };
    // Count complete headers, even before any pixel rows, to avoid
    // allocating a table larger than its entire source.
    if file
        .remaining()
        .is_some_and(|n| u64::from(count) * ORIGIN as u64 > n)
    {
        return 0;
    }
    let list = storage.allocate(8);
    if list == 0 {
        return 0;
    }
    let table = storage.allocate(size);
    if table == 0 && count != 0 {
        storage.release(list);
        return 0;
    }
    r.set_u32(list + 4, table);
    for i in 0..count {
        let image = load(r, file, storage);
        if image == 0 {
            // Only completed members own a record and a pixel allocation.
            r.set_u32(list, i);
            free_list(r, list, storage);
            return 0;
        }
        r.set_u32(table + 4 * i, image);
    }
    r.set_u32(list, count);
    list
}

pub(crate) fn at(r: Records<'_>, list: u32, index: u32) -> Option<u32> {
    if list == 0 || index == 0 {
        return Some(0);
    }
    if index > r.u32(list) {
        return None;
    }
    Some(r.u32(r.u32(list + 4) + 4 * (index - 1)))
}

pub(crate) fn surface(r: Records<'_>, image: u32) -> Option<Surface> {
    if image == 0 || r.u32(image + DEPTH) != 16 {
        return None;
    }
    let base = r.u32(image + SURFACE);
    let mut layout = Layout::new(r.u32(image + WIDTH) as i32, r.u32(image + HEIGHT) as i32)?;
    layout.pitch = r.u32(image + PITCH);
    if base == 0 || layout.pitch < 2 * layout.width as u32 {
        return None;
    }
    let bytes = layout.pitch.checked_mul(layout.height as u32)?;
    r.readable(base, bytes as usize)
        .then_some(Surface { base, layout })
}
