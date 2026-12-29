//! Four local corners define the player's footprint. Each movement step
//! traces the four changes of position, followed by the four current edges.
use super::{
    Actor, COLLIDER, Footprint, HISTORY, MODEL, PROFILE, PUSH, Records, Shape, TURN, World, add,
    store_vector,
};
use crate::actors::pilots::HEADING;
use crate::contacts::{self, Part};
use crate::geometry::{Basis, root_q16, sincos};
use core::array::from_fn;

const PREVIOUS: u32 = 32;
const BOX: u32 = 0x2dc;
const FACING: u32 = 160;
const ROLL: u32 = 240;

fn corners(r: Records<'_>, body: Shape, history: u32) -> Footprint {
    let pose = body.pose(r);
    from_fn(|i| {
        let local = history + 8 * i as u32;
        let packed = from_fn(|j| i32::from(r.u16(local + 2 * j as u32) as i16));
        pose.model_point(packed)
    })
}

fn remember(r: Records<'_>, history: u32, points: &Footprint) {
    for (i, &point) in points.iter().enumerate() {
        store_vector(r, history + PREVIOUS + 12 * i as u32, point);
    }
}

/// A change of form updates the solid box and the previous corners
/// together. The blend adjusts the two horizontal dimensions differently.
pub fn refresh_shape(r: Records<'_>, player: Actor, blend: i32) {
    let body = Shape::at(player.key() + MODEL);
    let bounds = Part::load(r, body.frame_box(r, body.box_table(r)));
    let [x, _, z] = bounds.center;
    let [rx, _, rz] = bounds.extent;
    // A full blend widens the walker by a quarter and doubles its depth.
    // The swept plane falls from 174 to 20 model units. The solid height
    // falls from 294 to 115. Keep the half-unit precision through rounding.
    let width = rx.wrapping_add((blend >> 2).wrapping_mul(rx) >> 16);
    let depth = ((blend >> 4) + 4096).wrapping_mul(rz) >> 12;
    let y = 174 + (blend.wrapping_mul(-154) >> 16);
    let z = z + (blend.wrapping_mul(rz) >> 16);
    let height = 294 + (blend.wrapping_mul(-358) >> 17);
    let pad = 65536i32.wrapping_sub(blend).wrapping_mul(51) >> 17;
    let profile = r.u32(player.key() + PROFILE);
    let history = profile + HISTORY;
    for i in 0..4 {
        let corner = history + 8 * i;
        let dx = if i == 1 || i == 2 { width } else { -width };
        let dz = if i < 2 { depth } else { -depth };
        r.set_u16(corner, (x + dx) as u16);
        r.set_u16(corner + 2, y as u16);
        r.set_u16(corner + 4, (z + dz) as u16);
    }
    remember(r, history, &corners(r, body, history));

    let collider = profile + COLLIDER;
    r.set_u16(collider + contacts::HEIGHT, height as u16);
    let part = r.u32(profile + BOX) + 8;
    r.set_u16(part, x as u16);
    r.set_u16(part + 2, (height + pad) as u16);
    r.set_u16(part + 10, depth as u16);
    r.set_u16(part + 6, width as u16);
    r.set_u16(part + 4, z as u16);
    r.set_u16(part + 8, (height - pad) as u16);

    let area = width
        .wrapping_mul(width)
        .wrapping_add(depth.wrapping_mul(depth));
    let volume = area.wrapping_add(height.wrapping_mul(height));
    let radius = root_q16((volume >> 8) as u32);
    r.set_u32(collider + contacts::VOLUME_RADIUS, radius);
    r.set_u16(part + 12, (radius >> 4) as u16);
    let flat = root_q16((area >> 8) as u32) >> 4;
    r.set_u16(collider + contacts::RADIUS, flat as u16);
    r.set_u16(part + 14, flat as u16);
}

fn axes(r: Records<'_>, actor: u32) -> Basis {
    let roll = r.u16(actor + ROLL);
    if roll == 0 {
        // Use the full facing vector, including vertical motion. Only
        // the cross product with the up axis uses the coarser scale.
        let forward = contacts::vector(r, actor + FACING);
        let side = |n: i32| (n >> 2).wrapping_mul(16384) >> 12;
        return [
            [side(forward[2]), 0, -side(forward[0])],
            [0, 65536, 0],
            forward,
        ];
    }
    let yaw = r.u16(actor + HEADING) & 4095;
    let roll = roll & 4095;
    let sample = |angle| {
        if angle == 0 {
            (0, 65536)
        } else {
            sincos(r, angle)
        }
    };
    let (sy, cy) = sample(yaw);
    let (sz, cz) = sample(roll);
    if yaw == 0 {
        return [[cz, sz, 0], [-sz, cz, 0], [0, 0, 65536]];
    }
    if roll == 0 {
        return [[cy, 0, -sy], [0, 65536, 0], [sy, 0, cy]];
    }
    // Combine signed products before rounding. Isolated rotations above
    // retain the two low bits of the original samples.
    let pair = |a: i32, b: i32| (a >> 2).wrapping_mul(b >> 2);
    [
        [pair(cz, cy) >> 12, sz, pair(cz, sy).wrapping_neg() >> 12],
        [pair(sz, cy).wrapping_neg() >> 12, cz, pair(sz, sy) >> 12],
        [sy, 0, cy],
    ]
}

fn project(surface: u32, x: i32, z: i32) -> (i32, i32) {
    match surface {
        1 => (x, 0),
        2 => (0, z),
        3 => {
            let along = x.wrapping_add(z) / 4;
            (along, along)
        }
        4 => {
            let across = x.wrapping_sub(z) / 4;
            (across, -across)
        }
        _ => (x, z),
    }
}

pub(super) fn walls(r: Records<'_>, world: &mut impl World, player: Actor, touched: bool) {
    let actor = player.key();
    let profile = r.u32(actor + PROFILE);
    let history = profile + HISTORY;
    for (i, column) in axes(r, actor).into_iter().enumerate() {
        store_vector(r, actor + MODEL + contacts::BASIS + 12 * i as u32, column);
    }
    let current = corners(r, Shape::at(actor + MODEL), history);
    let previous = from_fn(|i| contacts::vector(r, history + PREVIOUS + 12 * i as u32));
    let hits = world.edges(r, &previous, &current);
    remember(r, history, &current);

    let center = |axis: usize| {
        current
            .iter()
            .fold(0i32, |sum, p| sum.wrapping_add(p[axis]))
            >> 2
    };
    let (x, z) = (center(0), center(2));
    const WALL_STEP: i32 = 0x24000;
    let strength = if touched { 2 * WALL_STEP } else { WALL_STEP };
    // Last ray wins for each surface. A player already pushed by actors
    // gets double wall strength once, independent of the contact count.
    let mut seen = 0;
    for hit in hits.into_iter().rev() {
        let surface = hit.surface & 7;
        if surface == 0 || seen & (1 << surface) != 0 {
            continue;
        }
        seen |= 1 << surface;
        r.set_u8(actor + TURN, surface as u8);
        let (dx, dz) = project(
            surface,
            x.wrapping_sub(hit.point[0]),
            z.wrapping_sub(hit.point[2]),
        );
        add(r, profile + PUSH, dx.signum() * strength);
        add(r, profile + PUSH + 8, dz.signum() * strength);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn diagonal_walls_wrap_before_truncating_toward_zero() {
        assert_eq!(project(3, -5, 2), (0, 0));
        assert_eq!(project(3, -6, 2), (-1, -1));
        assert_eq!(project(4, 2, 6), (-1, 1));
        assert_eq!(project(1, 7, 9), (7, 0));
        assert_eq!(project(2, 7, 9), (0, 9));
        assert_eq!(project(3, i32::MAX, 1), (-536870912, -536870912));
        assert_eq!(project(4, i32::MIN, 1), (536870911, -536870911));
    }
}
