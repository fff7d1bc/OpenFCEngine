//! Camera coordinates project into quarter pixels. Models keep two sets
//! of clipping flags, one for game decisions and one for the wider view.
//! Both use full coordinates before the packed screen values wrap.
use crate::{
    geometry::{Vec3, product},
    records::Records,
};

pub(crate) use crate::mission::phase::SPLIT;
pub(super) const WIDTH: i32 = 640 * 4;
pub(super) const HEIGHT: i32 = 480 * 4;
pub(super) const LIST_NEAR: i32 = 1029;
const QUAD_NEAR: i32 = 64;

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Frustum {
    PackedCenter,
    PackedVolume,
    WorldVolume,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(i32)]
pub enum Clip {
    Outside,
    Near,
    Inside,
}

pub fn clip(
    r: Records<'_>,
    [x, y, z]: Vec3,
    radius: i32,
    kind: Frustum,
    horizontal: impl FnOnce(i32) -> i32,
) -> Clip {
    // Packed positions have four fewer fractional bits. Only a volume
    // can cross the near plane while its center is still behind it.
    let world = kind == Frustum::WorldVolume;
    let depth = if world { z } else { z << 4 };
    let (distance, near) = match kind {
        Frustum::PackedCenter => (depth, 4096),
        Frustum::PackedVolume => (depth.wrapping_add(radius), LIST_NEAR),
        Frustum::WorldVolume => (depth.wrapping_add(radius), 1536),
    };
    if distance <= near {
        return Clip::Near;
    }

    // Only the horizontal bound changes for split screen. The two
    // outer planes include their edges, with signed 32-bit limits.
    let split = u32::from(r.u8(SPLIT) != 0);
    let scale = 4 + split;
    let side = (x << (scale + if world { 0 } else { 4 })).wrapping_abs();
    let side_limit = (radius << scale)
        .wrapping_add(depth.wrapping_mul(5))
        .wrapping_add(radius.wrapping_mul(3) >> (scale - 2));
    if horizontal(side) > side_limit {
        return Clip::Outside;
    }
    let height = (y << if world { 6 } else { 10 }).wrapping_abs();
    let height_limit = depth
        .wrapping_mul(15)
        .wrapping_add(radius << 6)
        .wrapping_add(radius.wrapping_mul(111) >> 6);
    if height <= height_limit {
        Clip::Inside
    } else {
        Clip::Outside
    }
}

pub trait Points {
    fn position(&self, index: u32) -> Vec3;
    fn set_xy(&mut self, index: u32, screen: [i16; 2]);
    fn margin(&self) -> u32;
    fn begin_columns(&mut self, count: u32) -> Option<u32>;
    fn set_mask(&mut self, index: u32, game: u8, display: Option<u8>);
}

pub(crate) fn center(r: Records<'_>) -> i32 {
    if r.u8(SPLIT) != 0 {
        WIDTH / 4
    } else {
        WIDTH / 2
    }
}

/// Reject only when every corner lies beyond the same screen edge.
/// Packet coordinates are quarter pixels. The player flash uses the
/// original viewport while beam effects may extend into a side margin.
pub fn intersects(r: Records<'_>, packet: super::packet::Packet, count: u32, margin: i32) -> bool {
    let width = 2 * center(r);
    let mut outside = 15u8;
    for i in 0..count {
        let p = packet.xy(i);
        let x = i32::from(r.u16(p) as i16);
        let y = r.u16(p + 2) as i16;
        outside &= u8::from(x < -margin)
            | (u8::from(x >= width + margin) << 1)
            | (u8::from(y < 0) << 2)
            | (u8::from(i32::from(y) >= HEIGHT) << 3);
    }
    outside == 0
}

pub(super) fn screen(center: i32, scale: i32, x: i32, y: i32) -> [i32; 2] {
    [
        center.wrapping_add(product(x, scale)),
        (HEIGHT / 2).wrapping_sub(product(y, scale)),
    ]
}

fn mask([x, y]: [i32; 2], center: i32, margin: u32) -> u8 {
    let width = (center as u32).wrapping_add(margin).wrapping_mul(2);
    let inside_x = (x as u32).wrapping_add(margin) < width;
    let inside_y = (0..HEIGHT).contains(&y);
    (u8::from(inside_x) << 6) | (u8::from(inside_y) << 7)
}

/// Effects own the packed vertices on the stack. Only permanent decals
/// drawn during the second terrain pass use a nonzero margin.
pub fn project_slice(r: Records<'_>, points: &mut [[i16; 3]], masks: &mut [u8], margin: u32) {
    struct Local<'a>(&'a mut [[i16; 3]], &'a mut [u8], u32);
    impl Points for Local<'_> {
        fn position(&self, index: u32) -> Vec3 {
            self.0[index as usize].map(i32::from)
        }
        fn set_xy(&mut self, index: u32, xy: [i16; 2]) {
            self.0[index as usize][..2].copy_from_slice(&xy);
        }
        fn margin(&self) -> u32 {
            self.2
        }
        fn begin_columns(&mut self, _: u32) -> Option<u32> {
            None
        }
        fn set_mask(&mut self, index: u32, game: u8, _: Option<u8>) {
            self.1[index as usize] = game;
        }
    }
    let count = points.len() as u32;
    project(r, &mut Local(points, masks, margin), count);
}

pub fn project(r: Records<'_>, points: &mut impl Points, count: u32) {
    if count as i32 <= 0 {
        return;
    }
    let center = center(r);
    let mut game_margin = None;
    let mut display_margin = None;
    for i in 0..count {
        let [x, y, depth] = points.position(i);
        let visible = depth > LIST_NEAR;
        let mut coords = [0; 2];
        let mut game = 1;
        if visible {
            coords = screen(center, 0x1000_0000 / depth, x, y);
            let margin = *game_margin.get_or_insert_with(|| points.margin());
            game = mask(coords, center, margin);
            points.set_xy(i, coords.map(|v| v as i16));
        }
        // A part may start at any point in the model. The display claims
        // this range once, after projecting its first vertex.
        if i == 0 {
            display_margin = points.begin_columns(count);
        }
        let display = display_margin.map(|m| if visible { mask(coords, center, m) } else { 1 });
        points.set_mask(i, game, display);
    }
}

/// A billboard has one depth and two extents. Only its origin gets the
/// screen-center bias, and it has a much closer near plane than a list.
pub fn quad(r: Records<'_>, [x, y, depth]: Vec3, size: [i16; 2]) -> Option<[[i16; 2]; 2]> {
    if depth <= QUAD_NEAR {
        return None;
    }
    let scale = 0x1000_0000 / depth;
    let origin = screen(center(r), scale, x, y).map(|v| v as i16);
    Some([origin, size.map(|v| product(i32::from(v), scale) as i16)])
}

#[cfg(test)]
mod tests;
