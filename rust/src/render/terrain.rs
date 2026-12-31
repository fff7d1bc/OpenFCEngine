//! Draw terrain in the PC's section, tile and face order. The camera
//! table also drives sprite visibility and must survive the second view.
use crate::{
    camera::VIEW,
    contacts::vector,
    geometry::{Basis, Vec3},
    records::Records,
    render::{
        packet::{self, Packet},
        projection,
    },
    terrain::{CLASSES, CORNERS, DIRECTORY, SECTION_HEADER, level, lighting},
};
use core::array::from_fn;

pub mod material;
mod visibility;
pub use material::material;
pub use visibility::prepare;
#[cfg(all(feature = "module-tests", not(test)))]
pub(crate) use visibility::tiles;
#[cfg(test)]
mod tests;

pub const TILES: u32 = 5;
pub(super) const SIDE: u32 = 17;
pub(super) const HEIGHTS: u32 = 3;
pub(super) const SAMPLE_BYTES: u32 = 8;
const NEAR: i32 = 1536;

pub fn entry(table: u32, row: u32, col: u32) -> u32 {
    table + 20 * (TILES * row + col)
}

pub trait Screen {
    fn begin(&mut self, z: u32, x: u32, table: u32);
    fn section(&mut self, section: u32, points: u32, origin: u32);
    fn room(&mut self, r: Records<'_>) -> bool;
    fn face(&mut self, packet: Packet, corners: [u32; 4], flowing: bool);
}

fn mask(x: i32, y: i32, center: i32, margin: i32) -> u8 {
    let horizontal = if x.wrapping_add(margin) < 0 {
        52
    } else if x < 2 * center + margin {
        50
    } else {
        56
    };
    let vertical = if y < 0 {
        28
    } else if y < projection::HEIGHT {
        14
    } else {
        44
    };
    horizontal & vertical
}

fn project(r: Records<'_>, out: u32, position: Vec3, up: Vec3, sample: u32, margin: u32) {
    // Missing heights and near points overwrite only the clip byte.
    r.set_u8(out + 7, 1);
    let height = r.u8(sample) as i8;
    if height == i8::MIN {
        return;
    }
    let coordinate =
        |i: usize| position[i].wrapping_add(up[i].wrapping_mul(i32::from(height)) >> 8);
    let z = coordinate(2);
    if z < NEAR {
        return;
    }
    r.set_u16(out + 4, (z >> 4) as u16);
    let center = projection::center(r);
    let [x, y] = projection::screen(center, 0x10000000 / z, coordinate(0), coordinate(1));
    r.set_u16(out, x as u16);
    r.set_u16(out + 2, y as u16);
    r.set_u8(out + 7, mask(x, y, center, margin as i32));
}

/// Each visible 4 × 4 group needs a 5 × 5 patch of corner heights.
/// Share the last column and row with any adjoining visible group.
pub fn visit_corners(groups: u32, mut visit: impl FnMut(u32, u32)) {
    let mut previous = 0;
    for row in 0..SIDE {
        let current = (groups << (row & !3)) & 0xf000;
        let active = current | previous;
        previous = current;
        let mut edge = 0;
        for col in (0..SIDE).step_by(4) {
            let seen = active & (0x8000 >> (col / 4)) != 0;
            let count = if seen { 4 } else { edge };
            for i in 0..count {
                visit(row, col + i);
            }
            edge = u32::from(seen);
        }
    }
}

fn corners(
    r: Records<'_>,
    section: u32,
    points: u32,
    origin: u32,
    groups: u32,
    basis: &Basis,
    margin: u32,
) {
    let start = vector(r, origin);
    visit_corners(groups, |row, col| {
        let position = from_fn(|i| {
            start[i]
                .wrapping_add(basis[0][i].wrapping_mul(row as i32))
                .wrapping_add(basis[2][i].wrapping_mul(col as i32))
        });
        let first = (row * SIDE + col) * HEIGHTS;
        for index in first..first + HEIGHTS {
            project(
                r,
                points + SAMPLE_BYTES * index,
                position,
                basis[1],
                section + 12 + index,
                margin,
            );
        }
    });
}

fn draw_face(
    r: Records<'_>,
    screen: &mut impl Screen,
    base: u32,
    command: u32,
    section: u32,
    tile: u32,
) {
    if !screen.room(r) {
        return;
    }
    let shape = CORNERS + 4 * ((command >> 15) & 127);
    let points: [u32; 4] = from_fn(|i| base + SAMPLE_BYTES * u32::from(r.u8(shape + i as u32)));
    let mut any = 0;
    let mut common = u8::MAX;
    for point in points {
        let code = r.u8(point + 7);
        any |= code;
        common &= code;
    }
    if any & 1 != 0 || (any & 2 == 0 && common != 0) {
        return;
    }
    let [a, b, c, d] = points;
    if command & 1 != 0 && packet::backface(r.u32(a), r.u32(b), r.u32(c)) {
        return;
    }
    // A triangle repeats its first vertex in the fourth slot.
    let depths = points.map(|p| i32::from(r.u16(p + 4) as i16));
    let depth = packet::polygon_depth(if a == d { 3 } else { 4 }, depths);
    let packet = Packet(r.u32(packet::CURSOR));
    let flowing =
        material::scrolling_surface(r, section, command) && lighting::scrolling_grid(r, section);
    screen.face(packet, points, flowing);
    r.set_u32(packet::CURSOR, packet.0 + packet::BYTES);
    r.set_u32(packet.0, depth as u32);
    for (i, p) in points.into_iter().enumerate() {
        r.set_u32(packet.xy(i as u32), r.u32(p));
    }
    r.set_u8(packet.0 + packet::BLEND, 1);
    material(r, packet, section, command, tile, None);
}

pub fn face_visible(command: u32, side: i32) -> bool {
    // At exactly zero distance both sides must allow the face.
    (side < 0 || command & 0x800 != 0) && (side > 0 || command & 0x1000 != 0)
}

fn tile_group(
    r: Records<'_>,
    screen: &mut impl Screen,
    section: u32,
    points: u32,
    z: u32,
    x: u32,
    mut tile: u32,
) {
    let offset = r.u16(section + DIRECTORY + 2 * tile) >> 4;
    let mut stream = section + SECTION_HEADER + u32::from(offset);
    let mut side = tile;
    let mut visited = 0;
    // Loaded sections retain their command count after relocation.
    // A copied table may have separate UV storage and no count. Each
    // of its sixteen tiles has at most fifteen faces in the directory.
    let rows = u32::from(r.u16(section + crate::terrain::sections::ROW_COUNT));
    let start = section + SECTION_HEADER;
    let available = r.remaining(start);
    let bytes = if rows == 0 && r.u32(section + 8) != start {
        u32::from(offset) + 16 * 15 * 4
    } else {
        rows * 4
    };
    let end = start + bytes.min(available);
    while visited < 16 && stream + 4 <= end {
        let mut command = r.u32(stream);
        stream += 4;
        let current = tile;
        let direction = r.u8(CLASSES + ((command >> 15) & 127)) & 7;
        if command & 1 != 0 {
            // The low bit closes the tile. The next group row begins
            // twelve positions beyond this one in the 16 × 16 section.
            command &= !1;
            tile += 1;
            visited += 1;
            if visited & 3 == 0 {
                tile += 12;
            }
        }
        let row = (current & 240).wrapping_sub(x);
        let col = ((current & 15) << 4).wrapping_sub(z);
        match direction {
            0 => command |= (command >> 11) & 1,
            1 => side = row,
            2 => side = col,
            3 => side = row.wrapping_add(col).wrapping_add(16),
            4 => side = row.wrapping_sub(col),
            _ => {}
        }
        if direction != 0 && !face_visible(command, side as i32) {
            continue;
        }
        let corner = current + (current >> 4);
        draw_face(
            r,
            screen,
            points + SAMPLE_BYTES * HEIGHTS * corner,
            command,
            section,
            current,
        );
    }
}

pub fn draw(
    r: Records<'_>,
    screen: &mut impl Screen,
    z: u32,
    x: u32,
    table: u32,
    basis: &Basis,
    margin: u32,
) {
    screen.begin(z, x, table);
    let points = r.u32(level::POINTS);
    let camera = r.u32(VIEW);
    let relative =
        |field, origin: u32| ((r.u32(field) as i32 >> 9) as u32).wrapping_sub(origin << 8);
    let camera_z = relative(camera + 8, z);
    let camera_x = relative(camera, x);
    r.set_u8(lighting::CURRENT, u8::MAX);
    for row in 0..TILES {
        for col in 0..TILES {
            let cell = entry(table, row, col);
            let mask = r.u32(cell);
            if mask == 0 {
                continue;
            }
            let section = r.u32(cell + 4);
            lighting::select(r, section);
            screen.section(section, points, cell + 8);
            corners(r, section, points, cell + 8, mask, basis, margin);
            // The lowest bit owns the group at the far corner.
            for i in 0..16 {
                if mask & (1 << i) != 0 {
                    let tile = 4 * (3 - (i & 3)) + 64 * (3 - (i >> 2));
                    tile_group(
                        r,
                        screen,
                        section,
                        points,
                        camera_z.wrapping_sub(256 * col),
                        camera_x.wrapping_sub(256 * row),
                        tile,
                    );
                }
            }
        }
    }
}

#[cfg(not(test))]
pub fn prepare_original(r: Records<'_>, z: u32, x: u32, table: u32, write: impl FnOnce(Basis)) {
    prepare(r, z, x, table, 0, |_| {}, write);
}
