//! A tactical viewport spans 24 rows and either 16 or 32 columns.
//! Grid descriptors, map points and low/high bounds are in Z,X order.
use super::{
    CLOCK, COMMAND, Packet, Records, SESSION, SESSION_MODE, SPLIT, colour,
    font::Label,
    half, panel, player,
    radar::{self, LOW_X, LOW_Z, Layer, SCALE_X, SCALE_Z},
    slot,
};
use crate::{
    actors::{HEAD, class},
    contacts::{Shape, VOLUME_RADIUS},
    render::{
        glow::Glow,
        packet::{BYTES, CAPACITY, CURSOR, RECORDS},
        wide::{PilotView, pilot_view},
    },
    terrain::GRID,
};

const TILE: i32 = 8192;
const HEIGHT: i32 = 24 * TILE;
use crate::terrain::CLASSES;
use crate::terrain::CORNERS;
use crate::terrain::SECTIONS;
const LIGHT_GRID: u32 = 0x50dc61;
const PLAYER_LABEL: u32 = 0x48c838;

pub trait Surface {
    fn section(&self, r: Records<'_>, section: u32);
    fn material(
        &self,
        r: Records<'_>,
        packet: u32,
        section: u32,
        command: u32,
        tile: u32,
        corners: &[[u16; 2]; 4],
    );
}

fn bounded(r: Records<'_>, value: i32, field: u32, pad: i32) -> i32 {
    let low = (r.u32(field) as i32).wrapping_add(pad);
    let high = (r.u32(field + 4) as i32).wrapping_sub(pad);
    // A small map can give inverted limits. Test the low edge first.
    if value < low {
        low
    } else if value > high {
        high
    } else {
        value
    }
}

fn window(r: Records<'_>, center: u32, expanded: bool) -> ([i32; 2], i32) {
    // The following pan starts from the same center on both machines,
    // even at a corner where the wider picture has to stop scrolling.
    let logical = if r.u8(SPLIT) != 0 { 16 } else { 32 };
    let z = bounded(
        r,
        r.u32(center + 8) as i32,
        LOW_Z,
        logical * TILE / 2 - 0x4000,
    );
    let x = bounded(r, r.u32(center) as i32, LOW_X, 0x14000);
    r.set_u32(center + 8, z as u32);
    r.set_u32(center, x as u32);
    let (z, tiles) = if expanded {
        (bounded(r, z, LOW_Z, 16 * TILE - 0x4000), 32)
    } else {
        (z, logical)
    };
    (
        [z.wrapping_sub(tiles * TILE / 2), x.wrapping_sub(HEIGHT / 2)],
        tiles,
    )
}

fn display_limit(r: Records<'_>) -> u32 {
    // Eight pings can use 32 triangles each. Leave room for the radar
    // frame, labels, flash, radio strips and both viewport commands.
    const TAIL: u32 = 8 * 32 + 64;
    r.u32(RECORDS) + (CAPACITY - TAIL) * BYTES
}

fn vertices([x, y]: [i32; 2], kind: u8, out: &mut [[u16; 2]; 4]) {
    let order: &[u8] = match kind {
        0 => &[0, 1, 3],
        1 => &[1, 2, 3],
        2 => &[0, 2, 3],
        3 => &[0, 1, 2],
        4 => &[0, 1, 2, 3],
        _ => return,
    };
    for (xy, &corner) in out.iter_mut().zip(order) {
        *xy = [
            (x + 20 * i32::from(corner == 1 || corner == 2)) as u16,
            (y + 20 * i32::from(corner >= 2)) as u16,
        ];
    }
}

fn faces(
    r: Records<'_>,
    surface: &impl Surface,
    section: u32,
    tile: u32,
    pos: [i32; 2],
    xy: &mut [[u16; 2]; 4],
) {
    let base = section + 3 * (tile + (tile >> 4) + 4);
    let entry = u32::from(r.u16(section + 972 + 2 * tile));
    let stream = section + 1488 + (entry >> 4);
    for i in 0..entry & 15 {
        let command = r.u32(stream + 4 * i);
        let face = (command >> 15) & 127;
        if face > 70 {
            return;
        }
        let heights: i32 = (0..4)
            .map(|j| i32::from(r.u8(base + u32::from(r.u8(CORNERS + 4 * face + j))) as i8))
            .sum();
        vertices(pos, r.u8(CLASSES + face) >> 3, xy);
        let packet = Packet::allocate(r);
        r.set_u32(packet.0, (1024 - heights) as u32);
        surface.material(r, packet.0, section, command, tile, xy);
    }
}

fn terrain(
    r: Records<'_>,
    surface: &impl Surface,
    [z, x]: [i32; 2],
    width: i32,
    limit: Option<u32>,
) {
    let first_z = z >> 13;
    let first_x = x >> 13;
    // A triangle leaves the fourth pair from the last quad intact,
    // even across section boundaries.
    let mut xy = [[0; 2]; 4];
    for row in (first_x >> 4)..=((first_x + 24) >> 4) {
        for col in (first_z >> 4)..=((first_z + width) >> 4) {
            let grid = r.u32(GRID);
            if limit.is_some()
                && (row as u32 >= r.u32(grid + 8).saturating_sub(1)
                    || col as u32 >= r.u32(grid + 4).saturating_sub(1))
            {
                // The map has a sentinel row and column. Clear borders
                // outside the playable sections remain empty.
                continue;
            }
            let cell = (row as u32)
                .wrapping_mul(r.u32(grid + 4))
                .wrapping_add(col as u32);
            let descriptor = r.u32((grid + 36).wrapping_add(cell << 2));
            let section = r.u32(r.u32(SECTIONS) + (descriptor & 0xfffc));
            surface.section(r, section);
            let axis =
                |index: i32, origin: i32| ((index * TILE - (origin & (TILE - 1))) * 80) >> 15;
            for i in 0..16 {
                let v = 16 * row + i - first_x;
                if !(0..=25).contains(&v) {
                    continue;
                }
                for j in 0..16 {
                    let u = 16 * col + j - first_z;
                    if (0..=width).contains(&u) {
                        // One tile encodes up to fifteen faces. Never
                        // start drawing it if the list cannot hold it.
                        if limit.is_some_and(|end| r.u32(CURSOR) + 15 * BYTES > end) {
                            return;
                        }
                        faces(
                            r,
                            surface,
                            section,
                            (16 * i + j) as u32,
                            [axis(u, z), axis(v, x)],
                            &mut xy,
                        );
                    }
                }
            }
        }
    }
}

fn projected(delta: i32) -> i32 {
    delta.wrapping_mul(80) >> 13
}

fn arrow(r: Records<'_>, actor: u32, shape: Shape, style: u8, low: [i32; 2], pilot: bool) {
    let bounds = shape.frame_box(r, shape.box_table(r));
    let scale = if pilot { 3 } else { 1 };
    let [x, y, z, dx, dz] = [0, 2, 4, 6, 10].map(|off| half(r, bounds + off));
    let pose = Shape::at(actor + 40).pose(r);
    let mut heights = 0i32;
    let points = [[-1, 1], [1, 1], [1, -1], [-1, -1]].map(|[a, b]| {
        let [u, h, v] = pose.model_point([x + a * dx * scale, y, z + b * dz * scale]);
        heights = heights.wrapping_add(h);
        [
            projected(v.wrapping_sub(low[0])),
            projected(u.wrapping_sub(low[1])),
        ]
    });
    let packet = Packet::allocate(r);
    let rgb = colour(r, style);
    r.set_u32(packet.0, (1024 - (heights >> 8)).max(1) as u32);
    r.set_u8(packet.0 + COMMAND, 0x53);
    let middle = core::array::from_fn(|i| (points[0][i] + points[1][i]) / 2);
    packet.set_xy(r, 0, middle);
    packet.set_xy(r, 1, points[2]);
    packet.set_xy(r, 2, points[3]);
    r.set_u32(packet.colour(2), rgb);
    r.set_u32(packet.colour(0), (rgb >> 1) & 0x7f7f7f7f);
    r.set_u32(packet.colour(1), rgb);
    if pilot {
        let label = core::array::from_fn(|i| (middle[i] + points[2][i] + points[3][i]) / 6 - 4);
        let assault = r.u32(r.u32(SESSION) + SESSION_MODE) == 1;
        Label::Record(PLAYER_LABEL).draw(r, label, if assault { 8 } else { 0 });
    }
}

fn unit(r: Records<'_>, actor: u32, low: [i32; 2], high: [i32; 2], side: u8) {
    if r.u32(actor + 8) as i32 <= 0 {
        return;
    }
    let style = r.u8(actor + 35);
    if style == 0 || r.u8(actor + 36) & 48 != 0 || r.u32(actor + 40) == 0 {
        return;
    }
    let pos = [r.u32(actor + 88) as i32, r.u32(actor + 80) as i32];
    let kind = r.u8(actor + 22);
    // Squad squares remain visible on the radar beyond the map edge.
    if style & 0xe0 == 0x40 && kind == class::SQUAD && r.u32(r.u32(SESSION) + SESSION_MODE) == 1 {
        let offset = if side != 0 && super::half_screen(r) {
            100
        } else {
            0
        };
        radar::square(r, radar::map(r, pos), offset, colour(r, style));
    }
    let pilot = kind == class::PLAYER;
    let key = if pilot {
        player(r, actor) + 0x25c
    } else {
        actor + 40
    };
    let radius = (r.u32(key + VOLUME_RADIUS) as i32).wrapping_mul(if pilot { 3 } else { 1 });
    if (0..2)
        .all(|i| pos[i].wrapping_add(radius) >= low[i] && pos[i].wrapping_sub(radius) <= high[i])
    {
        arrow(r, actor, Shape::at(key), style, low, pilot);
    }
}

fn pings(r: Records<'_>, actor: u32, low: [i32; 2], width: i32) {
    let radius = (r.u32(CLOCK) & 255) * 2;
    let pad = 103 * radius as i32;
    radar::markers(r, actor, Layer::Map, |[z, x], style| {
        let dz = z.wrapping_sub(low[0]);
        let dx = x.wrapping_sub(low[1]);
        let inside = |d: i32, n| d.wrapping_add(pad) >= 0 && d < n + pad;
        if inside(dz, width) && inside(dx, HEIGHT) {
            Glow {
                star: false,
                primary: colour(r, style),
                secondary: 0,
                cap: 32,
                size: radius,
                bias: 0xe00,
                phase: 0,
            }
            .draw(r, [projected(dz) as i16, projected(dx) as i16, 4096]);
        }
    });
}

pub fn draw(r: Records<'_>, surface: &impl Surface, actor: u32, center: u32) {
    let expanded = pilot_view(r) == PilotView::Selected;
    let limit = expanded.then(|| display_limit(r));
    let (low, tiles) = window(r, center, expanded);
    let width = tiles * TILE;
    let high = [low[0].wrapping_add(width), low[1].wrapping_add(HEIGHT)];
    r.set_u8(LIGHT_GRID, 255);
    terrain(r, surface, low, tiles, limit);
    let side = slot(r, actor);
    let mut key = r.u32(HEAD);
    while key != 0 && limit.is_none_or(|end| r.u32(CURSOR) + 2 * BYTES <= end) {
        unit(r, key, low, high, side);
        key = r.u32(key);
    }
    let [z, x] = radar::map(r, low);
    let extent = |field, n| ((r.u32(field) as i32) >> 8).wrapping_mul(n) >> 24;
    let w = extent(SCALE_Z, width);
    let h = extent(SCALE_X, HEIGHT);
    let mut left = (z + w).clamp(0, 53) - w;
    let top = (x + h).clamp(0, 53) - h;
    if side != 0 && super::half_screen(r) {
        left += 100;
    }
    panel(r, 0x7fff, [2 * left + 6, 2 * top + 6], [2 * w, 2 * h], true);
    pings(r, actor, low, width);
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    struct Grid;
    impl Surface for Grid {
        fn section(&self, _: Records<'_>, section: u32) {
            assert_eq!(section, 0x501000);
        }
        fn material(&self, _: Records<'_>, _: u32, _: u32, _: u32, tile: u32, _: &[[u16; 2]; 4]) {
            assert_eq!(tile, 0);
        }
    }

    #[test]
    fn expanded_map_skips_sentinels_and_reserves_the_overlay_tail() {
        fixture(0x480000, 0xa0000, |r| {
            let grid = 0x500000;
            r.set_u32(GRID, grid);
            r.set_u32(grid + 4, 2);
            r.set_u32(grid + 8, 2);
            r.set_u32(SECTIONS, 0x500400);
            r.set_u32(0x500400, 0x501000);
            for i in 1..4 {
                r.set_u32(grid + 36 + 4 * i, 4); // no section in the sentinel cells
            }
            r.set_u16(0x501000 + 972, 15);
            r.set_u32(RECORDS, 0x490000);
            let end = display_limit(r);
            for (room, emitted) in [(400, 15), (15, 15), (14, 0)] {
                let at = end - room * BYTES;
                r.set_u32(CURSOR, at);
                terrain(r, &Grid, [-2 * TILE; 2], 32, Some(end));
                assert_eq!(r.u32(CURSOR), at + emitted * BYTES);
            }
        });
    }

    #[test]
    fn expanding_at_either_edge_never_moves_the_next_pan() {
        fixture(0x480000, 0xa0000, |r| {
            r.set_u8(SPLIT, 1);
            let center = 0x505000;
            let size = 96 * TILE;
            r.set_u32(LOW_Z + 4, size as u32);
            r.set_u32(LOW_X + 4, size as u32);
            for z in [0, size / 2, size] {
                let sample = |expanded| {
                    r.set_u32(center, 0);
                    r.set_u32(center + 8, z as u32);
                    let (low, tiles) = window(r, center, expanded);
                    ([r.u32(center), r.u32(center + 8)], low, tiles)
                };
                let (logical, small, width) = sample(false);
                let (retained, large, full) = sample(true);
                assert_eq!(logical, retained);
                assert_eq!((width, full), (16, 32));
                assert_eq!(small[1], large[1]);
                let expected = match z {
                    0 => -2 * TILE,
                    z if z == size => size - 30 * TILE,
                    _ => z - 16 * TILE,
                };
                assert_eq!(large[0], expected);
            }
        });
    }
}
