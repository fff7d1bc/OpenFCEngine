//! Billboards use a center and dimensions. For a decal the same record
//! holds the center and four transformed corners, each with twelve fractional bits.
use super::{FLAGS, Records, Vec3, grid};
use crate::{
    cells::mask,
    geometry::{model_vector, world_axes},
};

pub(super) const MASK: u32 = 18;
pub(super) const BOUND: u32 = 20;
pub(super) const POINTS: u32 = 24;
pub(super) const BILLBOARD: u8 = 4;
pub(super) const ROTATED: u8 = 8;
const LOCAL: i32 = (1 << 17) - 1;

fn bound([width, height]: [i32; 2]) -> u32 {
    // Overflow in the size difference affects which dimension wins.
    if height.wrapping_sub(width) < 0 {
        width as u32
    } else {
        height as u32
    }
}

fn store(r: Records<'_>, point: u32, value: Vec3) {
    for (i, c) in value.into_iter().enumerate() {
        r.set_u16(point + 2 * i as u32, c as u16);
    }
}

pub fn place(r: Records<'_>, node: u32, [x, y, z]: Vec3, size: [i32; 2], [yaw, pitch, roll]: Vec3) {
    grid::relocate(r, node, x, z);
    let flags = r.u8(node + FLAGS);
    r.set_u32(node + BOUND, bound(size));
    let [width, height] = size;
    let [half_x, half_z] = [height / 2, width / 2];
    let center = [(x & LOCAL) >> 4, y >> 4, (z & LOCAL) >> 4];
    if flags & BILLBOARD != 0 {
        store(r, node + POINTS, center);
        r.set_u16(node + 32, (width >> 4) as u16);
        r.set_u16(node + 34, (height >> 4) as u16);
        if yaw == 0 {
            r.set_u8(node + FLAGS, flags & !ROTATED);
        } else {
            r.set_u16(node + 36, yaw as u16);
            r.set_u8(node + FLAGS, flags | ROTATED);
        }
    } else {
        let basis = world_axes(r, yaw, pitch, roll);
        let (a, b) = (half_x >> 4, half_z >> 4);
        for (i, (dx, dz)) in [(0, 0), (-a, b), (a, b), (a, -b), (-a, -b)]
            .into_iter()
            .enumerate()
        {
            let offset = model_vector(&basis, [dx, 0, dz]);
            let p = core::array::from_fn(|j| center[j].wrapping_add(offset[j]));
            store(r, node + POINTS + 8 * i as u32, p);
        }
    }
    r.set_u16(
        node + MASK,
        mask(x as u32, z as u32, half_x as u32, half_z as u32),
    );
}

#[test]
fn dimensions_compare_the_wrapped_difference() {
    assert_eq!(bound([18, 37]), 37);
    assert_eq!(bound([i32::MAX, i32::MIN]), i32::MIN as u32);
    assert_eq!(bound([i32::MIN, i32::MAX]), i32::MIN as u32);
}
