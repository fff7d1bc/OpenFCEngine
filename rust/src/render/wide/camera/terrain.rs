//! Prepare the original 5 × 5 view and four overlapping corner views.
//! The center wins every overlap, including invisible entries, preserving
//! its rounded world coordinates. Visit each extra decal cell once.
use super::{
    BASE, BASIS, CURSOR, Camera, Display, MAX_PACKETS, ORIGINAL_LIMIT, POINT_BYTES, POINTS,
    RECORDS, SCRATCH, STRIDE, TABLE, TABLE_BYTES, Validation, policy, restore::Pass, room,
};
use crate::{
    contacts::{basis, store_basis},
    geometry::Basis,
    records::Records,
    render::terrain::{TILES, entry, prepare},
    terrain::{GRID, SECTION_HEADER, SECTIONS, level},
};
type Checked<T> = Result<T, &'static str>;
const SPAN: usize = TILES as usize + 2;
const FIRST_CELL: u32 = 36;
const MAX_DECALS: u32 = 384;
struct Window {
    z: u32,
    x: u32,
    max_z: u32,
    max_x: u32,
}
struct Draw {
    field: Field,
    terrain: u32,
    total: u32,
    sections: u32,
    extra: u32,
}

/// The wider terrain pass has already projected every visible cell.
/// Retain its exact mask for models, including the extra ring of tiles.
#[derive(Clone, Copy)]
pub(super) struct Field {
    x: u32,
    z: u32,
    masks: [[u32; SPAN]; SPAN],
}

impl Field {
    pub(super) fn contains(&self, x: i32, z: i32, bit: u32) -> bool {
        let row = (1 + x - self.x as i32) as usize;
        let col = (1 + z - self.z as i32) as usize;
        row < SPAN && col < SPAN && self.masks[row][col] & bit != 0
    }
}

impl Validation {
    fn window(&self, r: Records<'_>, z: u32, x: u32) -> Checked<Window> {
        let grid = r.u32(GRID);
        if !self.valid(r, grid, FIRST_CELL) {
            return Err("grid header unreadable");
        }
        let width = r.u32(grid + 4);
        let height = r.u32(grid + 8);
        let declared = r.u32(grid);
        if !(TILES + 1..=512).contains(&width) || !(TILES + 1..=512).contains(&height) {
            return Err("grid dimensions unsupported");
        }
        if !(1..=0x3fff).contains(&declared) {
            return Err("declared section count unsupported");
        }
        // The disk stride includes a sentinel column. FIRST_CELL skips
        // it, and the final sentinel row lies outside the runtime grid.
        let max_z = width - 1 - TILES;
        let max_x = height - 1 - TILES;
        if z > max_z || x > max_x {
            return Err("stock terrain origin outside runtime grid");
        }
        if !self.valid(r, grid, FIRST_CELL + 4 * (width * (height - 1) - 1)) {
            return Err("runtime grid cells unreadable");
        }
        let sections = r.u32(SECTIONS);
        for row in x.saturating_sub(1)..=(x + TILES).min(height - 2) {
            for col in z.saturating_sub(1)..=(z + TILES).min(width - 2) {
                let cell = r.u32(grid + FIRST_CELL + 4 * (row * width + col));
                let id = (cell & 0xfffc) / 4;
                if !(1..=declared).contains(&id) {
                    return Err("runtime section ID outside declared count");
                }
                if !sections
                    .checked_add(id * 4)
                    .is_some_and(|p| self.valid(r, p, 4) && self.valid(r, r.u32(p), SECTION_HEADER))
                {
                    return Err("shifted section pointer unreadable");
                }
            }
        }
        Ok(Window { z, x, max_z, max_x })
    }
    fn ground(
        &self,
        r: Records<'_>,
        display: &impl Display,
        window: Window,
        margin: u32,
    ) -> Checked<Draw> {
        let mut visited = [0u8; SPAN];
        let mut masks = [[0; SPAN]; SPAN];
        let mut sections = 0;
        let mut extra = 0;
        for (dz, dx) in [(0, 0), (-1, -1), (1, -1), (-1, 1), (1, 1)] {
            let z = window.z.saturating_add_signed(dz).min(window.max_z);
            let x = window.x.saturating_add_signed(dx).min(window.max_x);
            // The producer intentionally leaves invisible records stale.
            // Start the private table empty on every shifted window.
            r.clear(TABLE, TABLE_BYTES as usize);
            let mut overflow = false;
            prepare(
                r,
                z,
                x,
                TABLE,
                margin,
                |_| overflow = true,
                |matrix| store_basis(r, BASIS, matrix),
            );
            if overflow {
                return Err("horizontal fixed-point overflow");
            }
            for row in 0..TILES {
                let ix = (1 + x - window.x + row) as usize;
                for col in 0..TILES {
                    let iz = (1 + z - window.z + col) as usize;
                    let p = entry(TABLE, row, col);
                    if visited[ix] & (1 << iz) != 0 {
                        r.set_u32(p, 0);
                        continue;
                    }
                    visited[ix] |= 1 << iz;
                    let mask = r.u32(p);
                    if mask != 0 {
                        if !self.valid(r, r.u32(p + 4), SECTION_HEADER) {
                            return Err("prepared section unreadable");
                        }
                        masks[ix][iz] = mask;
                        sections += 1;
                        extra += u32::from(dz != 0);
                    }
                }
            }
            if !display.terrain(r, z, x, TABLE, &basis(r, BASIS), margin) {
                return Err("private packet capacity or cursor");
            }
        }
        if !room(r, 0) {
            return Err("terrain output cursor");
        }
        let terrain = (r.u32(CURSOR) - BASE) / STRIDE;
        if terrain == 0 {
            return Err("empty wider terrain");
        }
        // A cell owns each sprite once and a sprite emits at most one
        // packet. Leave later composition free to drop just this tail.
        if terrain <= MAX_PACKETS - MAX_DECALS {
            for (row, line) in masks.iter().enumerate() {
                for (col, &mask) in line.iter().enumerate() {
                    if mask != 0 {
                        display.decals(
                            r,
                            window.z + col as u32 - 1,
                            window.x + row as u32 - 1,
                            mask,
                            margin,
                        );
                    }
                }
            }
        }
        if !room(r, 0) {
            return Err("terrain output cursor");
        }
        Ok(Draw {
            field: Field {
                x: window.x,
                z: window.z,
                masks,
            },
            terrain,
            total: (r.u32(CURSOR) - BASE) / STRIDE,
            sections,
            extra,
        })
    }
}

impl Camera {
    fn draw_extra(
        &mut self,
        r: Records<'_>,
        display: &impl Display,
        window: Window,
        margin: u32,
        scaled: Basis,
    ) -> Checked<Draw> {
        if !self.allocated {
            if !display.allocate(SCRATCH) {
                return Err("drawing scratch unavailable");
            }
            self.allocated = true;
        }
        self.tags.expand();
        let pass = self.snapshot.save(r, Pass::Terrain);
        r.copy(r.u32(level::POINTS), POINTS, POINT_BYTES as usize);
        store_basis(r, BASIS, scaled);
        r.clear(BASE, super::BYTES as usize);
        display.begin(margin);
        r.set_u32(CURSOR, BASE);
        r.set_u32(level::POINTS, POINTS);
        let output = self.check.ground(r, display, window, margin);
        self.snapshot.restore(r, pass);
        if !display.finish() {
            return Err("private packet capacity or cursor");
        }
        output
    }
    pub fn terrain(
        &mut self,
        r: Records<'_>,
        display: &impl Display,
        z: u32,
        x: u32,
        table: u32,
        scaled: Basis,
    ) {
        let base = r.u32(RECORDS);
        let begin = r.u32(CURSOR);
        display.terrain(r, z, x, table, &scaled, 0);
        let end = r.u32(CURSOR);
        self.begin(if display.capturing() { base } else { 0 });
        self.world.start = begin;
        let margin = policy(r, display.margin());
        if margin == 0 {
            return;
        }
        if begin < base
            || end <= begin
            || !(begin - base).is_multiple_of(STRIDE)
            || !(end - begin).is_multiple_of(STRIDE)
            || end - base > ORIGINAL_LIMIT * STRIDE
        {
            return self.refuse("stock terrain arena range");
        }
        if !self.check.valid(r, table, TABLE_BYTES) {
            return self.refuse("stock prepared table unreadable");
        }
        if !self.check.valid(r, r.u32(level::POINTS), POINT_BYTES) {
            return self.refuse("stock point scratch unreadable");
        }
        let draw = match self
            .check
            .window(r, z, x)
            .and_then(|window| self.draw_extra(r, display, window, margin, scaled))
        {
            Ok(draw) => draw,
            Err(reason) => return self.refuse(reason),
        };
        self.margin = margin;
        self.field = Some(draw.field);
        self.original = base;
        self.terrain_count = draw.terrain;
        self.append(begin..end, draw.total);
        if self.counts.frames.is_multiple_of(500) {
            crate::log!(
                "wide terrain sections={} extra={} packets={} stock={} margin={margin} restored=1",
                draw.sections,
                draw.extra,
                draw.terrain,
                (end - begin) / STRIDE
            );
        }
        self.counts.frames = self.counts.frames.wrapping_add(1);
    }
}
