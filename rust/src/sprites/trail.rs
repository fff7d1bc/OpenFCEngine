//! A ribbon leaf keeps one billboard as it grows, moves and fades.
use super::{Records, Template, color, place, random, remove, vector};

const ORIGIN: u32 = 4;
const RADIUS: u32 = 16;
const RED: u32 = 21;
const YAW: u32 = 26;
pub(crate) const SPRITE: u32 = 36;
const RETRY_WIDTH: i32 = 0x500;

fn tint(r: Records<'_>, leaf: u32) -> [u8; 3] {
    core::array::from_fn(|i| r.u8(leaf + RED + i as u32))
}

pub fn start(r: Records<'_>, leaf: u32) {
    let position = vector(r, leaf + ORIGIN);
    let yaw = (random::primary() & 4095) as i16;
    r.set_u16(leaf + YAW, yaw as u16);
    let width = (r.u16(leaf + RADIUS) << 1) as i16;
    let request = Template {
        position,
        width,
        height: width,
        flags: 22,
        floor: -1,
        elevation: (position[1] >> 4) as i16,
        yaw,
        interval: -1,
        color: tint(r, leaf),
        ..Template::default()
    };
    r.set_u32(leaf + SPRITE, 0);
    let sprite = request.spawn(r, 10);
    r.set_u32(leaf + SPRITE, sprite.node);
    if sprite.node != 0 {
        color(r, sprite.node, tint(r, leaf));
    }
}

pub fn update(r: Records<'_>, leaf: u32) {
    let width = i32::from(r.u16(leaf + RADIUS) as i16) << 5;
    let node = r.u32(leaf + SPRITE);
    if node == 0 {
        if width > RETRY_WIDTH {
            start(r, leaf);
        }
        return;
    }
    let origin = vector(r, leaf + ORIGIN);
    color(r, node, tint(r, leaf));
    let yaw = i32::from(r.u16(leaf + YAW) as i16);
    place(r, node, origin, [width; 2], [yaw, 0, 0]);
}

pub fn release(r: Records<'_>, leaf: u32) {
    let node = r.u32(leaf + SPRITE);
    if node != 0 {
        remove(r, node);
        r.set_u32(leaf + SPRITE, 0);
    }
}
