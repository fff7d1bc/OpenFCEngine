//! Route motion can supply a new position, a new facing, both or neither.
//! A fall consumes this result before it replaces the facing itself.
use super::*;
use crate::geometry::{Vec3, coarse_cross, normalize, smooth, world_axes};

use super::route::{FACED, HEADING, LOCK_PITCH};
const REFRESH: u32 = 512;

/// A missing surface leaves the original up axis intact. Its elevation
/// still reads as zero for an upright vehicle or a falling one.
pub type Surface = Option<(i32, Vec3)>;

pub fn pose(r: Records<'_>, actor: Actor, floor: impl Fn(Vec3, bool) -> Surface) {
    let a = actor.key();
    let route = a + ROUTE;
    let flags = r.u32(route + FLAGS);
    let shape = actor.shape();
    let sample = |normal| floor(vector(r, a + 80), normal);
    if flags & LOCK_PITCH != 0 {
        if flags & REFRESH != 0 {
            r.set_u32(a + 84, sample(false).map_or(0, |(height, _)| height) as u32);
        }
        let x = r.u32(route + HEADING) as i32;
        let z = r.u32(route + HEADING + 8) as i32;
        shape.set_basis(r, [[z, 0, x.wrapping_neg()], [0, 65536, 0], [x, 0, z]]);
    } else if flags & REFRESH != 0 {
        let old = vector(r, a + 56);
        let up = smooth(old, sample(true).map_or(old, |(_, normal)| normal));
        let side = normalize(r, coarse_cross(up, vector(r, route + HEADING)));
        shape.set_basis(r, [side, up, coarse_cross(side, up)]);
    } else {
        let (pitch, roll) = if flags & PHASE == 0 {
            (half(r, route + PITCH), half(r, route + BANK))
        } else {
            (r.u32(a + FALL_PITCH) as i32, half(r, a + FALL_ROLL))
        };
        shape.set_basis(r, world_axes(r, half(r, route + YAW), pitch, roll));
        shape.refresh_center(r);
    }
}

fn fall(
    r: Records<'_>,
    actor: Actor,
    elapsed: u32,
    moved: bool,
    floor: impl Fn(Vec3, bool) -> Surface,
) {
    let a = actor.key();
    let route = a + ROUTE;
    let pitch = r.u32(a + FALL_PITCH).wrapping_add(elapsed.wrapping_mul(2)) & 4095;
    r.set_u8(a + CADENCE_HIGH, r.u8(a + CADENCE_HIGH) | 1);
    r.set_u32(
        a + FALL_PITCH,
        if (1001..3072).contains(&pitch) {
            1000
        } else {
            pitch
        },
    );
    let rate = u32::from(r.u16(a + FALL_RATE));
    let speed = r.u32(a + FALL_SPEED);
    let roll = rate
        .wrapping_mul(elapsed)
        .wrapping_add(u32::from(r.u16(a + FALL_ROLL)))
        & 4095;
    r.set_u32(
        a + FALL_SPEED,
        speed.wrapping_add(((elapsed as i32) >> 1) as u32),
    );
    r.set_u16(a + FALL_ROLL, roll as u16);

    let surface = floor(vector(r, a + 80), false).map_or(0, |(height, _)| height);
    let mut distance = (elapsed as i32).wrapping_mul(r.u32(a + FALL_SPEED) as i32);
    let ground = surface.wrapping_add(actor.shape().volume_radius(r) >> 1);
    let y = r.u32(a + 84) as i32;
    if y.wrapping_sub(distance) < ground {
        distance = y.wrapping_sub(ground);
        r.set_u16(a + HEALTH, u16::MAX);
        r.set_u32(route + FLAGS, r.u32(route + FLAGS) | PHASE);
    }
    // A prior route update owns Y. Altitude loses the same distance
    // either way, including a signed correction at the floor.
    if !moved {
        r.set_u32(a + 84, y.wrapping_sub(distance) as u32);
    }
    let old = r.u16(route + ALTITUDE);
    r.set_u16(route + ALTITUDE, old.wrapping_sub((distance >> 4) as u16));
}

/// The change mask is the result of the synchronous route update. Read the
/// phase only after it has returned, including after a scripted reversal.
pub fn after_route(
    r: Records<'_>,
    actor: Actor,
    elapsed: u32,
    mut changes: u32,
    floor: impl Fn(Vec3, bool) -> Surface,
) -> u32 {
    let flags = r.u32(actor.key() + ROUTE + FLAGS);
    if flags & PHASE == FALLING {
        fall(r, actor, elapsed, changes != 0, &floor);
        changes = FACED;
    }
    if changes != 0 {
        if changes & FACED != 0 || flags & REFRESH != 0 {
            pose(r, actor, floor);
        }
        actor.shape().refresh_center(r);
    }
    changes
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    const A: u32 = 0x10000;

    #[test]
    fn falling_always_reduces_altitude_and_only_changes_unclaimed_y() {
        fixture(A, 4096, |r| {
            let actor = Actor::at(A).unwrap();
            let route = A + ROUTE;
            r.set_u32(A + 40, A + 512);
            r.set_u32(A + 512 + 52, A + 1024);
            for changes in 0..=3 {
                r.set_u32(route + FLAGS, FALLING | LOCK_PITCH);
                r.set_u16(route + ALTITUDE, 40);
                r.set_u32(A + 84, 200);
                r.set_u32(A + 104, 8);
                r.set_u32(A + FALL_PITCH, 999);
                r.set_u32(A + FALL_SPEED, 20);
                r.set_u16(A + HEALTH, 10);
                let result = after_route(r, actor, 8, changes, |_, _| Some((100, [0; 3])));
                assert_eq!(result, FACED);
                assert_eq!(r.u32(A + 84), if changes == 0 { 104 } else { 200 });
                assert_eq!(r.u16(route + ALTITUDE), 34);
                assert_eq!(r.u32(A + FALL_PITCH), 1000);
                assert_eq!(actor.health(r), -1);
                assert_eq!(r.u32(route + FLAGS) & PHASE, PHASE);
            }
        });
    }

    #[test]
    fn terrain_basis_discards_two_bits_before_the_cross_product() {
        fixture(A, 512, |r| {
            let actor = Actor::at(A).unwrap();
            r.set_u32(A + ROUTE + FLAGS, REFRESH);
            r.set_u32(A + ROUTE + HEADING, 3);
            r.set_u32(A + 60, 65536);
            pose(r, actor, |_, _| None);
            assert_eq!(vector(r, A + 44), [0; 3]);
            assert_eq!(vector(r, A + 68), [0; 3]);
        });
    }

    #[test]
    fn unlocked_pose_preserves_the_old_up_axis_off_terrain() {
        fixture(A, 512, |r| {
            let actor = Actor::at(A).unwrap();
            r.set_u32(A + ROUTE + FLAGS, REFRESH);
            r.set_u32(A + 60, 65536);
            pose(r, actor, |_, normal| {
                assert!(normal);
                None
            });
            assert_eq!(vector(r, A + 56), [0, 65536, 0]);
        });
    }
}
