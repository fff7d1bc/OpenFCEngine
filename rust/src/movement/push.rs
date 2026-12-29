//! Push direction belongs to the contacted model. The player keeps only
//! the horizontal components after rotating the local push back to world.
use super::{Actor, MODEL, PROFILE, PUSH, Records, Shape, TURN, add};
use crate::actors::DELTA;
use crate::contacts::{Part, RADIAL};
use crate::geometry::{Basis, Vec3, model_vector, planar, product, transpose};
use core::array::from_fn;

fn radial(r: Records<'_>, player: Actor, other: Shape) {
    let body = Shape::at(player.key() + MODEL);
    let origin = body.pose(r).origin;
    let center = other.center(r);
    let (length, direction) = planar([
        center[0].wrapping_sub(origin[0]),
        center[2].wrapping_sub(origin[2]),
    ]);
    let reach = other.volume_radius(r).wrapping_add(body.volume_radius(r));
    // Clamp the signed gap before scaling it by the tick duration.
    let gap = length.wrapping_sub(reach).clamp(-4096, 4096);
    let scale = gap.wrapping_mul(r.u32(DELTA) as i32) << 1;
    let [x, z] = direction.map(|d| product(d, scale));
    add(r, r.u32(player.key() + PROFILE) + PUSH, x);
    add(r, r.u32(player.key() + PROFILE) + PUSH + 8, z);
}

fn direction(delta: Vec3, extent: Vec3, flags: u32) -> Vec3 {
    const STRONG_PUSH: u32 = 0x400;
    let strength = if flags & STRONG_PUSH != 0 {
        0x4000
    } else {
        0x2400
    };
    let outward = delta.map(|d| if d < 0 { -strength } else { strength });
    let inside = |axis: usize| delta[axis].wrapping_abs() < extent[axis];
    // Outside the vertical interval a tilted box can convert a vertical
    // term to a horizontal one. Keep all components until rotation.
    let [x, _, z] = outward;
    if !inside(1) {
        return outward;
    }
    match (inside(0), inside(2)) {
        (true, true) => [x / 2, 0, z / 2],
        (true, false) => [0, 0, z],
        (false, true) => [x, 0, 0],
        (false, false) => [x, 0, z],
    }
}

fn part(r: Records<'_>, player: Actor, other: Shape, inverse: &Basis, key: u32, flags: u32) {
    let center = Shape::at(player.key() + MODEL).center(r);
    let pose = other.pose(r);
    let offset = from_fn(|i| center[i].wrapping_sub(pose.origin[i]) >> 4);
    let local = model_vector(inverse, offset);
    let bounds = Part::load(r, key);
    let delta = from_fn(|i| local[i] - bounds.center[i]);
    let push = model_vector(&pose.basis, direction(delta, bounds.extent, flags));
    let pending = r.u32(player.key() + PROFILE) + PUSH;
    add(r, pending, push[0] << 4);
    add(r, pending + 8, push[2] << 4);
}

pub(super) fn queue(r: Records<'_>, player: Actor, other: Shape, mask: u32, flags: u32) {
    #[cfg(all(feature = "module-tests", not(test)))]
    crate::module_tests::contacts::observe(2, other.key(), mask, flags);

    if mask & RADIAL != 0 {
        radial(r, player, other);
    } else {
        // The contacted model owns the low halfword. Its parts run
        // from the top bit down, with bit zero reserved for radial hits.
        let table = other.box_table(r);
        let mut key = other.frame_box(r, table);
        let inverse = transpose(&other.pose(r).basis);
        let count = (r.u32(table) as i32).min(16);
        for i in 0..count {
            if mask & (0x8000 >> i) != 0 {
                part(r, player, other, &inverse, key, flags);
            }
            key = key.wrapping_add(r.u32(table + 4));
        }
    }
    // Even an empty part mask requests a response before steering.
    let turn = player.key() + TURN;
    r.set_u8(turn, r.u8(turn) | 0x10);

    #[cfg(all(feature = "module-tests", not(test)))]
    {
        let pending = r.u32(player.key() + PROFILE) + PUSH;
        crate::module_tests::contacts::observe(
            3,
            r.u32(pending),
            r.u32(pending + 8),
            u32::from(r.u8(turn)),
        );
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn edges_and_tilt() {
        assert_eq!(direction([1, -1, 2], [2, 2, 3], 0), [0x1200, 0, 0x1200]);
        assert_eq!(direction([1, -1, -3], [2, 2, 3], 0), [0, 0, -0x2400]);
        assert_eq!(
            direction([1, -2, -3], [2, 2, 3], 0x400),
            [0x4000, -0x4000, -0x4000]
        );
    }

    #[test]
    fn only_a_radial_push_reloads_the_profile_for_z() {
        use crate::records::fixture;
        for boxed in [false, true] {
            fixture(0x4a0000, 0x80000, |r| {
                let player = Actor::at(0x500000).unwrap();
                let other = 0x4a1000;
                let table = 0x4a3000;
                // X aliases the profile key. The first addition redirects
                // the profile so the choice of destination for Z is visible.
                let old = player.key() + PROFILE - PUSH;
                let next = old - if boxed { 147456 } else { 9216 };
                r.set_u32(player.key() + PROFILE, old);
                r.set_u32(old + PUSH + 8, 77);
                r.set_u32(next + PUSH + 8, 123);
                r.set_u32(DELTA, 5);
                r.set_u32(other, 0x4a2000);
                r.set_u32(0x4a2000 + 52, table);
                r.set_u32(table, 2);
                r.set_u32(table + 4, 16);
                for i in 0..3 {
                    r.set_u32(other + 4 + 16 * i, 65536);
                    r.set_u16(table + 8 + 16 + 6 + 2 * i, 2);
                }
                r.set_u32(other + 40, 48);
                r.set_u32(other + 48, 48);
                r.set_u32(other + 52, 1536);
                r.set_u32(other + 60, 2048);
                r.set_u32(player.key() + MODEL + 64, 2048);
                r.set_u32(other + 64, 2048);
                let mask = if boxed { 0x4000 } else { 0x4001 };
                queue(r, player, Shape::at(other), mask, 0);
                assert_eq!(r.u32(player.key() + PROFILE), next);
                assert_eq!(
                    r.u32(old + PUSH + 8) as i32,
                    if boxed { 77 - 147456 } else { 77 }
                );
                assert_eq!(
                    r.u32(next + PUSH + 8) as i32,
                    if boxed { 123 } else { 123 - 12288 }
                );
            });
        }
    }
}
