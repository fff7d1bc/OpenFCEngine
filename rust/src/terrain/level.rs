//! The level owns one terrain grid. Actor contacts, rendering and the
//! tactical map use different resolutions of the same play area.
use super::{
    GRID, SECTION_COUNT, SECTIONS, SUPPORT_COUNT, flight,
    lighting::{DYNAMIC, LIGHT_SAMPLES},
};
use crate::{
    actors::{grid, props},
    catalogue::chunks::{Chunks, HEADER},
    catalogue::materials::{MODEL_PALETTES, MODEL_SURFACES, TERRAIN},
    catalogue::models::{BANK_BYTES, BANKS},
    contacts::contact_ring,
    records::Records,
    sprites,
};

#[cfg(test)]
mod tests;

const DESCRIPTOR: u32 = 0x4a31a8;
const VIEW_WORK: u32 = 0x4a3ab4;
pub(crate) const SHEETS: u32 = 0x50dc20;
pub(crate) const POINTS: u32 = 0x50dc4c;
const POINT_BYTES: u32 = 17 * 17 * 3 * 8;
pub(super) const LIGHT_COUNT: u32 = 0x50dc60;
pub(crate) const MAP_Z: u32 = 0x4a3ae8;
pub(crate) const MAP_X: u32 = 0x4a3af0;
pub(crate) const SCALE_Z: u32 = 0x4a3af8;
pub(crate) const SCALE_X: u32 = 0x4a3afc;
const VIEW_BUFFERS: [u32; 3] = [grid::LISTS, grid::LISTS + 4, VIEW_WORK];

pub fn begin(r: Records<'_>, allocate: impl Fn(u32) -> u32) {
    let buffer = |field, bytes| {
        let key = allocate(bytes);
        r.set_u32(field, key);
        // Initial scratch clears the recorded extent, including padding.
        // The later sprite and prop indices clear just the requested size.
        r.clear(key, r.u32(key - 4) as usize);
        key
    };
    // Two 16x16 light arrays followed by their shared clock.
    r.clear(LIGHT_SAMPLES, (DYNAMIC - LIGHT_SAMPLES) as usize);
    r.clear(grid::CENTERS, 16);
    r.set_u32(SUPPORT_COUNT, 0);
    r.set_u32(flight::DATA, 0);
    r.set_u8(DYNAMIC, 0);
    r.set_u32(GRID, 0);
    r.set_u32(DESCRIPTOR, 0);
    buffer(SECTIONS, 4 * SECTION_COUNT);
    let points = buffer(POINTS, POINT_BYTES);
    r.set_u32(TERRAIN, 0);
    r.clear(SHEETS, (POINTS - SHEETS) as usize);
    r.set_u8(LIGHT_COUNT, 0);
    // Model loading borrows the terrain projection buffer for its
    // vertex, normal, radius and reference pointer banks, in that order.
    const { assert!(4 * BANK_BYTES <= POINT_BYTES) }
    for (i, field) in BANKS.into_iter().enumerate() {
        r.set_u32(field, points + i as u32 * BANK_BYTES);
    }
    r.set_u32(MODEL_SURFACES, 0);
    r.set_u32(MODEL_PALETTES, 0);
    r.set_u32(grid::CELLS, 0);
    for field in VIEW_BUFFERS {
        r.set_u32(field, allocate(1024));
    }
    for slot in 0..2 {
        r.set_u8(contact_ring(slot), 0);
    }
}

pub fn end(r: Records<'_>, release: impl Fn(u32)) {
    // The entity pass owns the sprite and prop indices. Free every other
    // live block in creation order within its group, rereading each link.
    let optional = |field| {
        let key = r.u32(field);
        if key != 0 {
            release(key);
        }
    };
    optional(SECTIONS);
    optional(DESCRIPTOR);
    optional(POINTS);
    for field in (SHEETS..POINTS).step_by(4) {
        optional(field);
    }
    optional(flight::DATA);
    optional(grid::CELLS);
    for field in VIEW_BUFFERS {
        release(r.u32(field));
    }
}

// The first runtime entry is at byte 36, after a sentinel. Keep the
// stored row stride but skip the final column and the final sentinel row.
pub(super) fn runtime_bytes(stride: u32, height: u32) -> Option<u32> {
    stride
        .checked_mul(height.checked_sub(1)?)?
        .checked_mul(4)?
        .checked_add(32)
}

#[derive(Debug, PartialEq, Eq)]
pub enum GridError {
    Chunks,
    Missing,
    Dimensions,
    Section,
    Storage,
}

struct Plan {
    key: u32,
    columns: u32,
    rows: u32,
    cells: u32,
}

impl Plan {
    fn read(r: Records<'_>, item: u32) -> Result<Self, GridError> {
        let mut chunks =
            Chunks::new(r, r.u32(item), r.u32(item + 32)).map_err(|_| GridError::Chunks)?;
        let mut last = None;
        while let Some(chunk) = chunks.next_span().map_err(|_| GridError::Chunks)? {
            if chunk.tag == u32::from_be_bytes(*b"GRDB") {
                last = Some(chunk);
            }
        }
        // Earlier GRDB records may be placeholders. Only the final one
        // supplies a playable grid.
        let chunk = last.ok_or(GridError::Missing)?;
        if chunk.span < HEADER + 36 {
            return Err(GridError::Dimensions);
        }
        let key = chunk.key + HEADER;
        let width = r.u32(key + 4);
        let height = r.u32(key + 8);
        let bytes = runtime_bytes(width, height).ok_or(GridError::Dimensions)?;
        if width < 2 || height < 2 || bytes > chunk.span - HEADER {
            return Err(GridError::Dimensions);
        }
        let columns = width - 1;
        let rows = height - 1;
        let cells = columns * rows;
        if cells.checked_mul(16).is_none() {
            return Err(GridError::Dimensions);
        }
        for row in 0..rows {
            let start = key + 36 + 4 * (row * width);
            for column in 0..columns {
                if r.u32(start + 4 * column) & 0xfffc >= 4 * SECTION_COUNT {
                    return Err(GridError::Section);
                }
            }
        }
        Ok(Self {
            key,
            columns,
            rows,
            cells,
        })
    }

    fn bounds(&self, r: Records<'_>) {
        let z = r.u32(self.key + 12);
        let x = r.u32(self.key + 16);
        r.set_u32(self.key + 12, x.wrapping_neg());
        r.set_u32(self.key + 16, 0);
        r.set_u32(self.key + 20, z.wrapping_neg());

        let border = r.u32(self.key + 24);
        for (field, scale, size, origin) in [
            (MAP_Z, SCALE_Z, self.columns, z),
            (MAP_X, SCALE_X, self.rows, x),
        ] {
            let low = (border << 17).wrapping_add(origin);
            // The PC radar's far X bound uses the original Z component too.
            let high = (size.wrapping_sub(border) << 17).wrapping_add(z);
            r.set_u32(field, low);
            r.set_u32(field + 4, high);
            let half = (high.wrapping_sub(low) as i32 >> 1) as u32;
            let unit = 0x80000000u32.checked_div(half).unwrap_or(0);
            r.set_u32(scale, unit.wrapping_mul(54));
        }
    }
}

pub fn install(
    r: Records<'_>,
    item: u32,
    allocate: impl Fn(u32) -> u32,
    release: impl Fn(u32),
) -> Result<(), GridError> {
    let plan = Plan::read(r, item)?;
    // Reserve all three indices before changing the descriptor in place.
    // Contacts have 4x4 cells per section. The two other indices hold
    // one sprite head and a prop head plus a visit stamp per section.
    let mut keys = [0; 3];
    for (i, size) in [16, 4, 8].into_iter().enumerate() {
        let key = allocate(size * plan.cells);
        if key == 0 {
            for &previous in &keys[..i] {
                release(previous);
            }
            return Err(GridError::Storage);
        }
        keys[i] = key;
    }
    r.set_u32(DESCRIPTOR, item);
    r.set_u32(GRID, plan.key);
    plan.bounds(r);
    r.set_u32(grid::FULL_WIDTH, 4 * plan.columns);
    r.set_u32(grid::FULL_HEIGHT, 4 * plan.rows);
    r.set_u32(grid::CELLS, keys[0]);
    r.set_u32(sprites::ROWS, plan.rows);
    r.set_u32(sprites::STRIDE, plan.columns);
    r.set_u32(sprites::GRID, keys[1]);
    r.clear(keys[1], 4 * plan.cells as usize);
    r.set_u32(props::ROWS, plan.rows);
    r.set_u32(props::COLUMNS, plan.columns);
    r.set_u32(props::GRID, keys[2]);
    r.clear(keys[2], 8 * plan.cells as usize);
    Ok(())
}
