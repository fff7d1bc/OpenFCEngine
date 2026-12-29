//! Visible cells contribute temporary billboards and permanent decals.
//! The wider pass owns only decals entirely outside the original view.
use super::{
    CLOCK, EXPIRY, FLAGS, GRID, LAST_GC, ROWS, STRIDE,
    grid::{self, NEXT, PROTECTED},
    image::{Image, blend},
    placement::{BILLBOARD, BOUND, MASK, POINTS, ROTATED},
};
use crate::{
    camera::{VIEW, View},
    contacts::{packed, vector},
    geometry::{Vec3, model_vector},
    records::Records,
    render::{
        material::DEPTH_BIAS,
        packet::{self, Packet},
        projection::{self, Clip, Frustum},
        wide,
    },
};

const TWO_SIDED: u8 = 1;
const TILES: u32 = 5;
const TILE_BYTES: u32 = 20;
const COLLECT_INTERVAL: u32 = 1200;

pub trait Screen {
    fn room(&self, r: Records<'_>) -> bool;
    fn light(&self, _: Records<'_>, node: u32, row: u32, column: u32);
}

/// Only an additive, visibly coloured billboard contributes a flame.
/// Its projected rectangle no longer carries an absolute position.
pub(crate) fn flame(r: Records<'_>, node: u32, row: u32, column: u32) -> Option<(u32, Vec3, i32)> {
    if r.u16(node) as i16 >= 0 {
        return None;
    }
    let colour = r.u32(node + FLAGS) & 0xffff_ff00;
    if colour & 0xf8f8_f800 == 0 {
        return None;
    }
    let [x, y, z] = packed(r, node + POINTS).map(|p| p * 16);
    let at = [
        ((row as i32) << 17).wrapping_add(x),
        y,
        ((column as i32) << 17).wrapping_add(z),
    ];
    let radius = i32::from(r.u16(node + 32) as i16) * 8;
    Some((colour, at, radius))
}

fn origin(row: u32, column: u32, [x, y, z]: Vec3) -> Vec3 {
    [
        ((row as i32) << 17).wrapping_sub(x) >> 4,
        y.wrapping_neg() >> 4,
        ((column as i32) << 17).wrapping_sub(z) >> 4,
    ]
}

fn reserve(r: Records<'_>, depth: i32) -> Packet {
    let packet = Packet::allocate(r);
    r.set_u32(packet.0, (depth - DEPTH_BIAS) as u32);
    packet
}

fn billboard(r: Records<'_>, node: u32, center: Vec3, flags: u8) -> Option<(Packet, Image)> {
    let image = Image::at(r, node);
    let extent = [32, 34].map(|field| r.u16(node + field) as i16);
    let projected = projection::quad(r, center, extent)?;
    let packet = reserve(r, center[2]);
    if flags & ROTATED != 0 {
        image.rotated(r, packet, node, projected);
    } else {
        image.rectangle(r, packet, projected);
    }
    Some((packet, image))
}

fn outside(corners: &[[i16; 3]; 4], right: i32) -> bool {
    corners.iter().all(|p| p[0] < 0) || corners.iter().all(|p| i32::from(p[0]) >= right)
}

fn decal(
    r: Records<'_>,
    screen: &impl Screen,
    node: u32,
    center: Vec3,
    flags: u8,
    margin: Option<u32>,
    mut corners: [[i16; 3]; 4],
) -> Option<(Packet, Image)> {
    let mut masks = [0; 4];
    projection::project_slice(r, &mut corners, &mut masks, margin.unwrap_or(0));
    if masks.into_iter().fold(0, |all, mask| all | mask) != 0xc0 {
        return None;
    }
    let xy = corners.map(|[x, y, _]| u32::from(x as u16) | (u32::from(y as u16) << 16));
    if flags & TWO_SIDED == 0 && packet::backface(xy[0], xy[1], xy[2]) {
        return None;
    }
    if margin.is_some() && (!outside(&corners, 2 * projection::center(r)) || !screen.room(r)) {
        return None;
    }
    let image = Image::at(r, node);
    // Depth samples the center followed by only the first three corners.
    let z = |i: usize| i32::from(corners[i][2]);
    let packet = reserve(r, packet::polygon_depth(4, [center[2], z(0), z(1), z(2)]));
    for (i, p) in xy.into_iter().enumerate() {
        r.set_u32(packet.xy(i as u32), p);
    }
    Some((packet, image))
}

fn draw(
    r: Records<'_>,
    screen: &impl Screen,
    node: u32,
    row: u32,
    column: u32,
    margin: Option<u32>,
) {
    // Sprites read the camera position at the start of the view record.
    let offset = origin(row, column, vector(r, r.u32(VIEW)));
    let basis = View::rotation(r);
    let point = |i: u32| {
        let local = packed(r, node + POINTS + 8 * i);
        model_vector(&basis, core::array::from_fn(|j| local[j] + offset[j]))
    };
    let flags = r.u8(node + FLAGS);
    let center = point(0);
    let radius = r.u32(node + BOUND) as i32;
    let (packet, image) = if flags & BILLBOARD != 0 {
        if projection::clip(r, center, radius, Frustum::PackedCenter, |x| x) != Clip::Inside {
            return;
        }
        let Some(pair) = billboard(r, node, center, flags) else {
            return;
        };
        if blend(flags) == 2 {
            screen.light(r, node, row, column);
        }
        pair
    } else {
        let corners = core::array::from_fn(|i| point(1 + i as u32).map(|v| v as i16));
        if projection::clip(r, center, radius, Frustum::PackedVolume, |x| {
            wide::horizontal(x as u32, projection::center(r), margin.unwrap_or(0))
        }) != Clip::Inside
        {
            return;
        }
        let Some(pair) = decal(r, screen, node, center, flags, margin, corners) else {
            return;
        };
        pair
    };
    // A light observer sees the reserved geometry before the material.
    image.bind(r, packet, node);
}

fn live(expiry: i32, now: impl FnOnce() -> i32) -> bool {
    expiry < 0 || now() < expiry
}

fn cell(
    r: Records<'_>,
    screen: &impl Screen,
    column: u32,
    row: u32,
    mask: u32,
    margin: Option<u32>,
) {
    let index = r.u32(STRIDE).wrapping_mul(row).wrapping_add(column);
    let mut node = r.u32(r.u32(GRID).wrapping_add(4u32.wrapping_mul(index)));
    while node != 0 {
        let expiry = r.u32(node + EXPIRY) as i32;
        let visible = if margin.is_some() {
            expiry < 0 && r.u8(node + FLAGS) & (BILLBOARD | PROTECTED) == 0
        } else {
            live(expiry, || r.u32(CLOCK) as i32)
        };
        if visible && mask & (r.u16(node + MASK) as i16 as u32) != 0 {
            draw(r, screen, node, row, column, margin);
        }
        node = r.u32(node + NEXT);
    }
}

pub fn margin(r: Records<'_>, screen: &impl Screen, column: u32, row: u32, mask: u32, margin: u32) {
    if r.u32(GRID) != 0 && column < r.u32(STRIDE) && row < r.u32(ROWS) {
        cell(r, screen, column, row, mask, Some(margin));
    }
}
pub fn visible(r: Records<'_>, screen: &impl Screen, column: u32, row: u32, mut visibility: u32) {
    if r.u32(GRID) == 0 {
        return;
    }
    let limit = r.u32(LAST_GC).wrapping_add(COLLECT_INTERVAL) as i32;
    if r.u32(CLOCK) as i32 > limit {
        grid::collect(r);
        r.set_u32(LAST_GC, r.u32(CLOCK));
    }
    for i in 0..TILES {
        for j in 0..TILES {
            let mask = r.u32(visibility);
            if mask != 0 {
                cell(
                    r,
                    screen,
                    column.wrapping_add(j),
                    row.wrapping_add(i),
                    mask,
                    None,
                );
            }
            visibility = visibility.wrapping_add(TILE_BYTES);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{
        records::fixture,
        render::packet::{BLEND, BYTES, COMMAND, CURSOR},
        sprites::{BITMAPS, RED},
    };
    use std::cell::Cell;

    const HEAD: u32 = 0x500000;
    const CAMERA: u32 = 0x500100;
    const ITEMS: u32 = 0x500200;
    const VIS: u32 = 0x500400;
    const NODE: u32 = 0x500700;
    const BASE: u32 = 0x500800;

    struct Display<'a>(Records<'a>);
    impl Screen for Display<'_> {
        fn room(&self, _: Records<'_>) -> bool {
            unreachable!()
        }
        fn light(&self, _: Records<'_>, node: u32, row: u32, column: u32) {
            assert_eq!((node, row, column), (NODE, 2, 3));
            assert_eq!(self.0.u32(CURSOR), BASE + BYTES);
            assert_eq!(self.0.u8(BASE + COMMAND), 0x51);
            self.0.set_u8(node + FLAGS, 0x24);
            self.0.set_u8(node + RED, 0x5b);
        }
    }

    #[test]
    fn only_a_stock_billboard_reports_light_and_then_binds_the_live_colour() {
        fixture(0x480000, 0xa0000, |r| {
            let screen = Display(r);
            r.set_u32(VIEW, CAMERA);
            r.set_u32(CAMERA, 2 << 17);
            r.set_u32(CAMERA + 8, 3 << 17);
            for i in 0..3 {
                r.set_u32(CAMERA + 40 + 16 * i, 65536);
            }
            r.set_u32(BITMAPS, ITEMS);
            r.set_u32(crate::terrain::level::SHEETS, ITEMS + 20);
            r.set_u32(GRID, HEAD);
            r.set_u32(STRIDE, 5);
            r.set_u32(ROWS, 5);
            r.set_u32(HEAD + 4 * 13, NODE);
            r.set_u32(VIS + TILE_BYTES * 13, 1 << 31);
            r.set_u16(NODE + MASK, 0x8000);
            r.set_u32(NODE + EXPIRY, u32::MAX);
            r.set_u8(NODE + FLAGS, 0x14);
            r.set_u16(NODE + POINTS + 4, 2000);
            r.set_u32(CURSOR, BASE);
            r.set_u8(BASE + COMMAND, 0x51);
            margin(r, &screen, 3, 2, u32::MAX, 427);
            assert_eq!(r.u32(CURSOR), BASE);
            visible(r, &screen, 0, 0, VIS);
            assert_eq!(r.u8(BASE + COMMAND), 0xbc);
            assert_eq!(r.u8(BASE + BLEND), 3);
            assert_eq!(r.u8(Packet(BASE).colour(0) + 1), 0x5b);
            assert_eq!(r.u8(Packet(BASE).uv(2)), 255);
        });
    }

    #[test]
    fn permanent_entries_skip_the_clock_and_signed_expiry_excludes_equality() {
        let ticks = [i32::MIN, -123, -1, 0, 1, 99, 100, i32::MAX];
        for now in ticks {
            for expiry in ticks {
                let read = Cell::new(false);
                assert_eq!(
                    live(expiry, || {
                        read.set(true);
                        now
                    }),
                    expiry < 0 || now < expiry
                );
                assert_eq!(read.get(), expiry >= 0);
            }
        }
    }

    #[test]
    fn shift_after_camera_subtraction_and_preserve_rows_on_the_x_axis() {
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
        for x in values {
            for z in values {
                let axis = |cell: i32, eye: i32| {
                    ((131072 * i64::from(cell) - i64::from(eye)) as i32).div_euclid(16)
                };
                assert_eq!(
                    origin(x as u32, z as u32, [z, x, x]),
                    [axis(x, z), axis(0, x), axis(z, x)]
                );
            }
        }
    }
}
