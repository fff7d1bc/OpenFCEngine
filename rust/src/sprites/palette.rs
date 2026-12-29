//! An animation owns a row of cropped images and 64 brightness levels.
//! Its pixels occupy two indexed pages inside a single allocation.
use super::{COUNT, DEFINITIONS, Records};
use crate::{mission::level, pool::Route};

pub(crate) const ANIMATIONS: u32 = 0x4a28f4;
pub(crate) const PALETTES: u32 = 0x4a2c04;
pub(crate) const PAGE: u32 = 0x50e2d8;
const PAGE_BYTES: u32 = 0x10000;
use crate::render::RENDERER;
use crate::render::RGB565;
const COLOURS: u32 = 256;
const LEVELS: u32 = 64;
const ROW_BYTES: u32 = 4 + LEVELS * COLOURS * 2;
const NEUTRAL: u32 = 4 + 32 * COLOURS * 2;
pub(super) const GROUP_BYTES: u32 = 12;
pub(super) const FRAME_BYTES: u32 = 8;

fn tint(pixel: u16, level: u32, rgb565: bool) -> u16 {
    // The high flag in the source supplies the low green bit in 565.
    let lane = |v: u16| ((u32::from(v & 31) * level + 16) >> 5).min(31) as u16;
    let rg = (lane(pixel >> 10) << 5) | lane(pixel >> 5);
    let flag = pixel & 0x8000;
    let high = if rgb565 {
        (rg << 6) | (flag >> 10)
    } else {
        (rg << 5) | flag
    };
    high | lane(pixel)
}

fn lighting(r: Records<'_>, mut src: u32, mut table: u32, count: u32) {
    let rgb565 = r.u32(RENDERER) == 0 && r.u8(RGB565) != 0;
    for _ in 0..count {
        r.set_u32(table, r.u32(src));
        src += 4;
        table += 4;
        for level in 0..LEVELS {
            for j in 0..COLOURS {
                r.set_u16(table, tint(r.u16(src + 2 * j), level, rgb565));
                table += 2;
            }
        }
        src += 2 * COLOURS;
    }
}

fn install(r: Records<'_>, resource: u32, alloc: impl Fn(u32, Route) -> u32) -> bool {
    let page = alloc(2 * PAGE_BYTES, Route::Heap);
    r.set_u32(PAGE, page);
    if page == 0 {
        return false;
    }
    r.set_u32(PAGE + 4, page + PAGE_BYTES);
    let mut source = r.u32(resource);
    let count = r.u32(source + 8);
    if count as i32 <= 0 {
        return false;
    }
    r.set_u32(COUNT, count);
    let definitions = alloc(count.wrapping_mul(4), Route::Low);
    r.set_u32(DEFINITIONS, definitions);
    if definitions == 0 {
        return false;
    }
    source += 12;
    for i in 0..count {
        let bytes = 4 + FRAME_BYTES * u32::from(r.u8(source + 2));
        let row = alloc(bytes, Route::Low);
        r.set_u32(definitions + 4 * i, row);
        if row == 0 {
            // The release walk owns exactly the prefix built so far.
            r.set_u32(COUNT, i);
            return false;
        }
        r.copy(source, row, bytes as usize);
        source += bytes;
    }
    let palettes = alloc(count.wrapping_mul(ROW_BYTES), Route::Low);
    r.set_u32(PALETTES, palettes);
    if palettes == 0 {
        return false;
    }
    lighting(r, source + 8, palettes, count);
    source += 16 + count * (4 + 2 * COLOURS);
    r.copy(source, page, (2 * PAGE_BYTES) as usize);

    let table = alloc(count.wrapping_mul(GROUP_BYTES).wrapping_add(4), Route::Low);
    if table == 0 {
        return false;
    }
    r.set_u32(table, count);
    for i in 0..count {
        let group = table + 4 + GROUP_BYTES * i;
        let row = r.u32(definitions + 4 * i);
        let frames = r.u8(row + 2);
        r.set_u8(group, frames);
        r.set_u8(group + 1, u32::from(r.u8(row + 3)).trailing_zeros() as u8);
        r.set_u32(group + 4, palettes + ROW_BYTES * i + NEUTRAL);
        r.set_u32(group + 8, row + 4);
        for j in 0..u32::from(frames) {
            let at = row + 10 + FRAME_BYTES * j;
            r.set_u8(at, r.u8(at).wrapping_add(128));
        }
    }
    r.set_u32(ANIMATIONS, table);
    true
}

pub fn load(r: Records<'_>, resource: u32, alloc: impl Fn(u32, Route) -> u32, free: impl Fn(u32)) {
    if !install(r, resource, alloc) {
        level::release_pyramid(r, &free);
    }
    free(resource);
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    use std::cell::{Cell, RefCell};

    #[test]
    fn both_formats_cover_every_input_and_brightness_lane() {
        for p in 0..=u16::MAX {
            for level in 0..=64 {
                let scale = |v: u16| ((u32::from(v % 32) * level + 16) / 32).min(31) as u16;
                let [r, g, b] = [p / 1024, p / 32, p].map(scale);
                assert_eq!(tint(p, level, false), (p & 32768) + 1024 * r + 32 * g + b);
                assert_eq!(tint(p, level, true), 2048 * r + 64 * g + 32 * (p >> 15) + b);
            }
        }
    }

    #[test]
    fn failures_drop_only_initialized_rows_in_reverse_order_then_release_the_resource() {
        const RESOURCE: u32 = 0x480000;
        const SLOTS: [u32; 6] = [0x520000, 0x540000, 0x540020, 0x540040, 0x550000, 0x570000];
        for failure in 0..=6 {
            fixture(RESOURCE, 0x100000, |r| {
                r.set_u32(RESOURCE, RESOURCE + 32);
                r.set_u32(RESOURCE + 40, 2);
                for i in 0..2 {
                    r.set_u8(RESOURCE + 46 + 12 * i, 1);
                    r.set_u8(RESOURCE + 54 + 12 * i, 128 + i as u8);
                }
                let index = Cell::new(0);
                let freed = RefCell::new(Vec::new());
                load(
                    r,
                    RESOURCE,
                    |bytes, route| {
                        let i = index.get();
                        assert_eq!(route, if i == 0 { Route::Heap } else { Route::Low });
                        assert_eq!(bytes, [131072, 8, 12, 12, 65544, 28][i]);
                        index.set(i + 1);
                        if failure == i { 0 } else { SLOTS[i] }
                    },
                    |key| freed.borrow_mut().push(key),
                );
                let mut expected = Vec::new();
                if failure < 6 {
                    for i in [3, 2, 1, 4, 0] {
                        if i < failure {
                            expected.push(SLOTS[i]);
                        }
                    }
                    assert_eq!(r.u32(COUNT), 0);
                    assert_eq!(r.u32(PAGE), 0);
                    assert_eq!(r.u32(ANIMATIONS), 0);
                } else {
                    assert_eq!(r.u32(ANIMATIONS), SLOTS[5]);
                    assert_eq!(r.u8(SLOTS[5] + 5), 32);
                    assert_eq!(r.u8(SLOTS[3] + 10), 1);
                }
                expected.push(RESOURCE);
                assert_eq!(freed.into_inner(), expected);
            });
        }
    }
}
