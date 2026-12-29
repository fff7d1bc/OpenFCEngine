//! Aircraft and guided shots sample the same field of signed heights.
//! Each terrain section contributes eight rows of eight samples. The
//! extra row and column along a section boundary belong to its neighbor.

use super::{GRID, SECTIONS};
use crate::{pool::Route, records::Records};

const ORIGIN: u32 = 0x4a3ad8;
const STRIDE: u32 = 0x4a3adc;
const LAST_ROW: u32 = 0x4a3ae0;
pub(super) const DATA: u32 = 0x4a3ae4;
const ROW: u32 = 17 * 3;
const SIDE: u32 = 8;

struct Field {
    grid: u32,
    stride: u32,
    border: u32,
    width: u32,
    height: u32,
    bytes: u32,
}

impl Field {
    fn plan(r: Records<'_>) -> Option<Self> {
        let grid = r.u32(GRID);
        if !r.readable(grid, 28) {
            return None;
        }
        let stride = r.u32(grid + 4);
        let rows = r.u32(grid + 8);
        let border = r.u32(grid + 24);
        // Keep one shared boundary when trimming the two border strips.
        let trim = border.checked_mul(2)?.checked_sub(1)?;
        let width = stride.checked_sub(trim)?.checked_mul(SIDE)?;
        let height = rows.checked_sub(trim)?.checked_mul(SIDE)?;
        let bytes = width.checked_mul(height)?;
        let cells = super::level::runtime_bytes(stride, rows)?;
        if bytes == 0 || !r.readable(grid, cells as usize) {
            return None;
        }
        Some(Self {
            grid,
            stride,
            border,
            width,
            height,
            bytes,
        })
    }

    fn peaks(&self, r: Records<'_>, scratch: u32) -> bool {
        let sections = r.u32(SECTIONS);
        let first = self.border - 1;
        for row in 0..self.height / SIDE {
            for col in 0..self.width / SIDE {
                let index = (row + first) * self.stride + col + first;
                let offset = r.u32(self.grid + 36 + 4 * index) & 0xfffc;
                if offset >= 4 * super::SECTION_COUNT || !r.readable(sections, offset as usize + 4)
                {
                    return false;
                }
                let section = r.u32(sections + offset);
                if !r.readable(section, (12 + 16 * ROW) as usize) {
                    return false;
                }
                let out = scratch + SIDE * (row * self.width + col);
                for y in 0..SIDE {
                    for x in 0..SIDE {
                        // Two rows by two columns, each with three layers.
                        let source = section + 12 + 2 * y * ROW + 6 * x;
                        let mut peak = i8::MIN;
                        for i in 0..6 {
                            peak = peak.max(r.u8(source + i) as i8);
                            peak = peak.max(r.u8(source + i + ROW) as i8);
                        }
                        r.set_u8(out + y * self.width + x, peak as u8);
                    }
                }
            }
        }
        true
    }

    fn smooth(&self, r: Records<'_>, scratch: u32, data: u32) {
        let sample = |at| i32::from(r.u8(at) as i8);
        for y in 0..self.height {
            let row = scratch + y * self.width;
            let above = if y == 0 { row } else { row - self.width };
            let below = if y + 1 == self.height {
                row
            } else {
                row + self.width
            };
            let column = |x| sample(above + x) + 2 * sample(row + x) + sample(below + x);
            for x in 0..self.width {
                // Both passes repeat the edge sample. Rounding is a signed
                // shift after bias, and a high obstacle must never be lowered.
                let left = x.saturating_sub(1);
                let right = (x + 1).min(self.width - 1);
                let sum = column(left) + 2 * column(x) + column(right);
                let value = sample(row + x).max((sum + 8) >> 4);
                r.set_u8(data + y * self.width + x, value as u8);
            }
        }
    }
}

pub fn build(r: Records<'_>, allocate: impl Fn(u32, Route) -> u32, release: impl Fn(u32)) -> bool {
    let Some(field) = Field::plan(r) else {
        return false;
    };
    let scratch = allocate(field.bytes, Route::High);
    if scratch == 0 {
        return false;
    }
    if !field.peaks(r, scratch) {
        release(scratch);
        return false;
    }
    let data = allocate(field.bytes, Route::Low);
    if data == 0 {
        release(scratch);
        return false;
    }
    field.smooth(r, scratch, data);
    release(scratch);
    r.set_u32(DATA, data);
    r.set_u32(STRIDE, field.width);
    r.set_u32(LAST_ROW, field.height - 2);
    r.set_u32(ORIGIN, (field.border << 17).wrapping_sub(0x1e000));
    true
}

/// Aircraft and guided shots use a signed height grid. X selects the row
/// and Z the column. Interpolate each row before blending between rows.
pub fn height(r: Records<'_>, position: u32) -> u32 {
    let origin = r.u32(ORIGIN);
    let stride = r.u32(STRIDE);
    let x = r.u32(position).wrapping_sub(origin) as i32;
    let z = r.u32(position + 8).wrapping_sub(origin) as i32;
    let row = x >> 14;
    let column = z >> 14;
    if column < 0
        || column > stride.wrapping_sub(2) as i32
        || row < 0
        || row > r.u32(LAST_ROW) as i32
    {
        return 0x8000;
    }
    let start = r
        .u32(DATA)
        .wrapping_add(stride.wrapping_mul(row as u32))
        .wrapping_add(column as u32);
    let blend = |a: i32, b: i32, pos: i32| a + (((b - a) * (pos & 0x3fff)) >> 14);
    let sample = |key| i32::from(r.u8(key) as i8) << 8;
    let height = |key| blend(sample(key), sample(key + 1), z);
    blend(height(start), height(start.wrapping_add(stride)), x) as u32
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn failed_section_and_field_allocation_leave_no_new_publication() {
        let grid = 0x4a0000;
        let sections = grid + 64;
        let scratch = grid + 1024;
        fixture(grid, 65536, |r| {
            r.set_u32(GRID, grid);
            r.set_u32(SECTIONS, sections);
            r.set_u32(grid + 4, 2);
            r.set_u32(grid + 8, 2);
            r.set_u32(grid + 24, 1);
            r.set_u32(DATA, 17);
            let allocate = |size, route| {
                assert_eq!(size, 64);
                if route == Route::High { scratch } else { 0 }
            };
            let releases = core::cell::Cell::new(0);
            let release = |key| {
                assert_eq!(key, scratch);
                releases.set(releases.get() + 1);
            };
            assert!(!build(r, allocate, release));
            r.set_u32(sections, grid + 2048);
            assert!(!build(r, allocate, release));
            r.set_u32(grid + 24, u32::MAX);
            assert!(!build(r, allocate, release));
            assert_eq!(releases.get(), 2);
            assert_eq!(r.u32(DATA), 17);
        });
    }

    #[test]
    fn height_interpolates_signed_rows_first() {
        fixture(0x4a0000, 0x10000, |r| {
            let (position, data) = (0x4a0100, 0x4a0200);
            let origin = 0xffff_ff00u32;
            r.set_u32(0x4a3ad8, origin);
            r.set_u32(0x4a3adc, 2);
            r.set_u32(0x4a3ae0, 0);
            r.set_u32(0x4a3ae4, data);
            r.set_u32(data, u32::from_le_bytes([128, 7, 111, 127]));
            r.set_u32(position, origin.wrapping_add(1273));
            r.set_u32(position + 8, origin.wrapping_add(8192));
            assert_eq!(height(r, position) as i32, -11918);
            r.set_u32(position + 8, origin - 1);
            assert_eq!(height(r, position), 0x8000);
        });
    }
}
