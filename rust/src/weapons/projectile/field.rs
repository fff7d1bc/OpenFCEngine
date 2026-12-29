//! Shell and mine velocities are per second. Gravity divides each wrapped
//! product by 300. Travel instead uses a 16.16 step rounded down once.
use super::{
    Actor, HEALTH, MOTION, Motion, POSITION, Records, SHELL_BYTES, SHELL_SOURCE, SHELL_SOURCE_ID,
    SOURCE, SOURCE_ID, SPEED, TEAM, Vec3, facing, half, normalize, refresh_owner, step,
    store_vector, vector,
};
use crate::actors::active::{self, Extent};
use crate::actors::fields;
use crate::actors::fields::VOICE;
use crate::geometry::{folded_length, world_axes};

const HZ: i32 = 300;
const STEP: i32 = 65536 / HZ;
const VELOCITY: u32 = 160;
const VERTICAL: u32 = VELOCITY + 4;
const SHELL_GRAVITY: u32 = 172;
const TYPE: u32 = 180;
const EFFECT: u32 = 181;
const SOURCE_CENTER: u32 = 200;
const HIT_FLAGS: u32 = 114;
const PARENT: u8 = 20;
const CHILD: u8 = 4;
const PREVIOUS: u32 = 172;
const GRAVITY: u32 = 184;
const REMAINING: u32 = 196;
const STATE: u32 = 208;
const ANGLE: u32 = 209;
const RADIUS: u32 = 210;
const SETTLED: u8 = 1;
const TRIGGERED: u8 = 2;

fn publish(r: Records<'_>, actor: Actor) -> Vec3 {
    let a = actor.key();
    let velocity = vector(r, a + VELOCITY);
    let [x, y, z] = velocity;
    let speed = folded_length([x, y, z]) / HZ;
    r.set_u32(a + SPEED, speed as u32);
    let direction = normalize(r, velocity);
    store_vector(r, a + MOTION, direction);
    direction
}

// The four lanes choose --, +-, -+, ++ for the horizontal signs.
fn offset(lane: i32, axis: u32, draw: u32) -> i32 {
    let sample = draw as i32;
    match axis {
        1 => -(lane * 8192 + (sample & 8191)),
        _ => {
            let bit = if axis == 0 { 1 } else { 2 };
            (sample & 16383) - if lane & bit == 0 { 16384 } else { 0 }
        }
    }
}

fn split(r: Records<'_>, world: &impl Motion, parent: Actor) {
    for lane in 0..4 {
        // Allocation failure consumes this lane and none of its draws.
        let Some(child) = world.allocate(r, SHELL_BYTES) else {
            continue;
        };
        let c = child.key();
        let id = child.id(r);
        let link = r.u32(c);
        for k in (0..SHELL_BYTES).step_by(4) {
            r.set_u32(c + k, r.u32(parent.key() + k));
        }
        r.set_u32(c + 8, id);
        r.set_u32(c, link);
        r.set_u8(c + TYPE, CHILD);
        r.set_u8(c + VOICE, u8::MAX);
        for axis in 0..3 {
            let delta = offset(lane, axis, world.draw());
            let key = c + VELOCITY + 4 * axis;
            r.set_u32(key, r.u32(key).wrapping_add_signed(delta));
        }
        let code = r.u8(parent.key() + EFFECT);
        if code != 0 {
            world.effect(child, code);
        }
    }
}

fn ground(a: Vec3, b: Vec3) -> i32 {
    let x = a[0].wrapping_sub(b[0]).wrapping_abs();
    let z = a[2].wrapping_sub(b[2]).wrapping_abs();
    let minor = if x.wrapping_sub(z) < 0 { x } else { z };
    z.wrapping_sub(minor >> 1).wrapping_add(x)
}

pub(super) fn shell(r: Records<'_>, world: &impl Motion, actor: Actor, elapsed: i32) {
    let a = actor.key();
    refresh_owner(r, actor, SHELL_SOURCE, SHELL_SOURCE_ID);
    let vertical = r.u32(a + VERTICAL) as i32;
    let gravity = r.u32(a + SHELL_GRAVITY) as i32;
    let next = vertical.wrapping_sub(gravity.wrapping_mul(elapsed) / HZ);
    r.set_u32(a + VERTICAL, next as u32);
    let origin = vector(r, a + POSITION);
    let proposed = step(origin, vector(r, a + VELOCITY), elapsed.wrapping_mul(STEP));
    let blocked = world.blocked(r, origin, proposed, true);
    // Both the crossing and the no-crossing sentinel leave only the half-unit bias.
    world.wreckage(16);
    if blocked {
        r.set_u16(a + HEALTH, u16::MAX);
        r.set_u8(a + HIT_FLAGS, r.u8(a + HIT_FLAGS) | 8);
    } else {
        actor.shape().set_origin(r, proposed);
    }
    publish(r, actor);
    if r.u8(a + TYPE) == PARENT && vertical >= 0 && next < 0 {
        split(r, world, actor);
    }
    // Children can change the parent's direction. The basis uses X and Y.
    // The retirement distance instead uses X and Z.
    let direction @ [x, y, z] = vector(r, a + MOTION);
    let side = if x.wrapping_abs().wrapping_add(y.wrapping_abs()) < 16 {
        [0, z.wrapping_neg(), x]
    } else {
        [z, 0, x.wrapping_neg()]
    };
    facing(r, actor, direction, side);
    if ground(vector(r, a + POSITION), vector(r, a + SOURCE_CENTER)) > 0x58000 {
        world.retire(r, actor);
    }
}

fn trigger(r: Records<'_>, world: &impl Motion, mine: Actor) {
    let a = mine.key();
    r.set_u32(a + REMAINING, HZ as u32);
    r.set_u8(a + STATE, (r.u8(a + STATE) & !SETTLED) | TRIGGERED);
    r.set_u16(a + RADIUS, 0);
    store_vector(r, a + VELOCITY, [0, -32768, 0]);
    r.set_u32(a + GRAVITY, 32768);
    r.set_u8(a + ANGLE, 0);
    world.trigger(r, mine);
}

fn overlaps(delta: Vec3, radius: i32, other: impl FnOnce() -> i32) -> bool {
    if delta.iter().any(|d| d.wrapping_abs() >= 65536) {
        return false;
    }
    let square = |n: i32| n.wrapping_mul(n) >> 12;
    let distance = delta
        .into_iter()
        .fold(0i32, |sum, d| sum.wrapping_add(square(d >> 4)));
    let other = other();
    let limit = square(radius).wrapping_add((2 * radius + other).wrapping_mul(other) >> 12);
    distance < limit
}

fn scan(r: Records<'_>, world: &impl Motion, mine: Actor) {
    let a = mine.key();
    let owner = refresh_owner(r, mine, SOURCE, SOURCE_ID);
    let radius = half(r, a + RADIUS);
    if radius == 0 {
        return;
    }
    // Radius and team are fixed for the scan. A trigger can grow or
    // shorten the roster and move the mine before the next candidate.
    let team = owner.map_or(255, |o| r.u8(o.key() + TEAM));
    for other in active::participants(r, Extent::Live) {
        if other.class(r) == 11 || r.u8(other.key() + TEAM) == team || other.flags(r) & 1 != 0 {
            continue;
        }
        let center = other.shape().center(r);
        let origin = vector(r, a + POSITION);
        let delta = core::array::from_fn(|i| center[i].wrapping_sub(origin[i]));
        if overlaps(delta, radius, || half(r, other.key() + fields::RADIUS)) {
            trigger(r, world, mine);
        }
    }
}

fn fall(vertical: i32, drop: i32) -> i32 {
    if vertical > 0 && drop > vertical {
        0
    } else {
        vertical.wrapping_sub(drop)
    }
}

fn settle(r: Records<'_>, actor: Actor, floor: i32) -> bool {
    let a = actor.key();
    let small = |key| (r.u32(key) as i32).wrapping_abs() < 6144;
    let vertical = r.u32(a + VERTICAL) as i32;
    let stopped = vertical.wrapping_abs() < 6144 && small(a + VELOCITY) && small(a + VELOCITY + 8);
    r.set_u32(a + POSITION + 4, floor as u32);
    if stopped {
        store_vector(r, a + VELOCITY, [0; 3]);
        r.set_u8(a + STATE, r.u8(a + STATE) | SETTLED);
        r.set_u16(a + HEALTH, u16::MAX);
    } else {
        r.set_u32(a + VERTICAL, (vertical.wrapping_mul(-5) / 8) as u32);
        for k in [a + VELOCITY, a + VELOCITY + 8] {
            r.set_u32(k, ((r.u32(k) as i32).wrapping_mul(7) / 8) as u32);
        }
    }
    stopped
}

fn travel(r: Records<'_>, world: &impl Motion, actor: Actor, elapsed: i32) -> bool {
    let a = actor.key();
    let floor = world
        .floor(r, vector(r, a + POSITION))
        .wrapping_add(actor.shape().volume_radius(r));
    if (r.u32(a + POSITION + 4) as i32) > floor {
        let vertical = r.u32(a + VERTICAL) as i32;
        let gravity = r.u32(a + GRAVITY) as i32;
        r.set_u32(
            a + VERTICAL,
            fall(vertical, gravity.wrapping_mul(elapsed) / HZ) as u32,
        );
    } else if settle(r, actor, floor) {
        return false;
    }
    let from = vector(r, a + POSITION);
    store_vector(r, a + PREVIOUS, from);
    let to = step(from, vector(r, a + VELOCITY), elapsed.wrapping_mul(STEP));
    actor.shape().set_origin(r, to);
    // Mines inspect the low byte. Shots and shells use the full surface code.
    if let Some((code, hit)) = world.trace(r, from, to)
        && code as u8 != 0
    {
        actor.shape().set_origin(r, hit);
        r.set_u16(a + HEALTH, u16::MAX);
        return true;
    }
    false
}

pub(super) fn mine(r: Records<'_>, world: &impl Motion, actor: Actor, elapsed: i32) {
    let a = actor.key();
    scan(r, world, actor);
    let state = r.u8(a + STATE);
    if state & SETTLED == 0 {
        if state & TRIGGERED != 0 {
            let angle = r.u8(a + ANGLE).wrapping_add(elapsed as u8);
            r.set_u8(a + ANGLE, angle);
            actor
                .shape()
                .set_basis(r, world_axes(r, i32::from(angle) << 4, 0, 0));
        }
        // A newly settled mine ages once. A direct hit skips both the
        // direction update and the countdown.
        if travel(r, world, actor, elapsed) {
            return;
        }
        publish(r, actor);
    }
    let left = (r.u32(a + REMAINING) as i32).wrapping_sub(elapsed);
    r.set_u32(a + REMAINING, left as u32);
    if left <= 0 {
        r.set_u16(a + HEALTH, u16::MAX);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn sensor_distance_rounds_the_terms_before_comparing() {
        assert!(overlaps([32767, 0, 0], 1024, || 1024));
        assert!(!overlaps([32768, 0, 0], 1024, || 1024));
        assert!(!overlaps([0, 0, -32767], 1024, || 1024));
        assert!(!overlaps([0, 0, 0], -1024, || 1024));
        assert!(overlaps([720; 3], 64, || 0));
        for n in [65536, -65536, i32::MIN + 1, i32::MAX] {
            assert!(!overlaps([0, n, 0], 1024, || panic!("outside axis bound")));
        }
        assert!(overlaps([i32::MIN, 0, 0], 1024, || 1024));
    }
    #[test]
    fn positive_vertical_velocity_stops_at_zero_for_one_tick() {
        assert_eq!(fall(2, 3), 0);
        assert_eq!(fall(0, 1), -1);
        assert_eq!(fall(-2, 3), -5);
        assert_eq!(fall(2, -3), 5);
        for lane in 0..4 {
            for draw in [0, 8191, 8192, 16383, u32::MAX] {
                assert_eq!(
                    offset(lane, 0, draw),
                    (draw & 16383) as i32 - if lane & 1 == 0 { 16384 } else { 0 }
                );
                assert_eq!(
                    offset(lane, 2, draw),
                    (draw & 16383) as i32 - if lane & 2 == 0 { 16384 } else { 0 }
                );
                assert_eq!(offset(lane, 1, draw), -(lane * 8192 + (draw & 8191) as i32));
            }
        }
    }
}
