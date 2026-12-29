//! Guidance consumes a saved travel step. Losing a lock can change the next
//! tick without undoing this tick's acceleration, steering or clearance.
use super::{
    Actor, HEALTH, MOTION, Motion, POSITION, PROXY, PROXY_OWNER, Records, SPEED, Vec3, from_fn,
    half,
    layout::{
        SOURCE,
        shot::{
            ACCELERATION, ANIMATION, BANK, BIASED, FIELD_SHOT, MODE, NOMINAL, OPERAND, OPTIONS,
            ORIGIN, PREVIOUS, RANGE, REACQUIRE, RISE, SPIN, STRAIGHT, SUBTYPE, TARGET, TIMER,
            TRACK,
        },
    },
    spawn, step, store_vector, vector,
};
use crate::actors::{class::PLAYER, pilots};
use crate::geometry::{coarse_cross, distance2, guidance, normalize, rotate, smooth, world_axes};
use crate::weapons::separation;

mod targets;
pub use targets::Guidance;

const CLIP: u32 = ANIMATION + 4;
const FRAME: u32 = ANIMATION + 12;
const SPLIT: u8 = 18;

/// A reflecting trigger becomes the source. The old source becomes
/// the target, but only its low identity word goes into the operand.
/// The saved target identity remains untouched.
pub fn redirect(r: Records<'_>, shot: Actor, trigger: Actor) {
    let a = shot.key();
    let source = r.u32(a + SOURCE.key);
    r.set_u32(a + TARGET.key, source);
    let id = r.u16(source + crate::actors::fields::ID);
    r.set_u32(a + SOURCE.key, trigger.key());
    r.set_u16(a + OPERAND, id);
    let identity = trigger.id(r);
    let y = r.u32(a + MOTION + 4) as i32;
    r.set_u32(a + SOURCE.id, identity);
    let x = r.u32(a + MOTION) as i32;
    r.set_u32(a + MODE, TRACK);
    r.set_u32(a + MOTION, (x >> 1) as u32);
    let z = r.u32(a + MOTION + 8) as i32;
    r.set_u16(a + NOMINAL, 218);
    r.set_u32(a + SPEED, 0);
    r.set_u16(a + ACCELERATION, 256);
    r.set_u32(a + MOTION + 4, (y >> 1) as u32);
    r.set_u32(a + MOTION + 8, (z >> 1) as u32);
}

fn animate(r: Records<'_>, world: &impl Guidance, shot: Actor, elapsed: i32) {
    let a = shot.key();
    let model = r.u32(a + 40);
    if model != 0 && r.u32(model + 16) != 0 {
        let amount = match r.u8(r.u32(a + CLIP) + 1) {
            1 => elapsed,
            2 => elapsed.wrapping_mul(r.u32(a + SPEED) as i32),
            _ => 0,
        };
        world.animate(r, shot, a + ANIMATION, amount as u32);
        world.bounds(r, shot, half(r, a + FRAME));
    }
}

fn accelerate(r: Records<'_>, a: u32, elapsed: i32) -> i32 {
    let acceleration = half(r, a + ACCELERATION);
    let limit = half(r, a + NOMINAL) << 4;
    let mut speed = r.u32(a + SPEED) as i32;
    if acceleration != 0 && speed < limit {
        speed = speed
            .wrapping_add(elapsed.wrapping_mul(acceleration) / 16)
            .min(limit);
        r.set_u32(a + SPEED, speed as u32);
    }
    elapsed.wrapping_mul(speed)
}

fn lift(r: Records<'_>, a: u32) {
    let rise = (r.u32(a + POSITION + 4) as i32).wrapping_sub(half(r, a + ORIGIN + 2) << 8);
    if rise > 0x4000 {
        r.set_u32(a + MODE, TRACK);
    }
    let mut direction = vector(r, a + MOTION);
    direction[1] = direction[1].wrapping_add(0x8000).wrapping_mul(3) / 4;
    let direction = normalize(r, direction);
    store_vector(r, a + MOTION, direction);
    store_vector(r, a + BANK, coarse_cross(direction, vector(r, a + 44)));
}

fn age(r: Records<'_>, a: u32, elapsed: i32) {
    let remaining = r.u16(a + TIMER).wrapping_sub(elapsed as u16);
    r.set_u16(a + TIMER, remaining);
    if (remaining as i16) < 0 {
        // Only one decay per tick. The division truncates toward zero,
        // whereas writing the nominal speed rounds down.
        let speed = (r.u32(a + SPEED) as i32) / 2;
        r.set_u32(a + SPEED, speed as u32);
        r.set_u16(a + NOMINAL, (speed >> 4) as u16);
        r.set_u16(a + TIMER, remaining.wrapping_add(300));
        if speed < 16 {
            r.set_u16(a + HEALTH, u16::MAX);
        }
    }
}

fn target_blinking(r: Records<'_>, target: Actor) -> bool {
    let player = match target.class(r) {
        PLAYER => target.key(),
        PROXY => pilots::owner(r, target),
        _ => return false,
    };
    let Some(player) = Actor::at(player) else {
        return false;
    };
    let block = r.u32(player.key() + pilots::BLOCK);
    block != 0 && pilots::blinking(r, block)
}

fn bank(r: Records<'_>, world: &impl Motion, a: u32, aim: Vec3) {
    let direction = vector(r, a + MOTION);
    let mut turn: Vec3 = from_fn(|i| aim[i].wrapping_sub(direction[i]));
    turn[1] = turn[1].wrapping_add(0x2000);
    store_vector(r, a + MOTION, normalize(r, smooth(direction, aim)));
    let turn = normalize(r, turn);
    world.wreckage(turn[0]);
    store_vector(r, a + BANK, smooth(vector(r, a + BANK), turn));
}

fn track(
    r: Records<'_>,
    world: &impl Motion,
    shot: Actor,
    elapsed: i32,
    travel: &mut i32,
) -> Option<Vec3> {
    let a = shot.key();
    age(r, a, elapsed);
    let Some(target) = TARGET.resolve(r, shot) else {
        r.set_u32(a + MODE, STRAIGHT);
        return None;
    };
    let mut predicted = target.shape().center(r);
    if target.id(r) as i32 > shot.id(r) as i32 {
        let speed = r.u32(target.key() + SPEED) as i32;
        predicted = step(
            predicted,
            vector(r, target.key() + MOTION),
            speed.wrapping_mul(elapsed),
        );
    }
    let position = vector(r, a + POSITION);
    let (mut distance, mut aim) = guidance(from_fn(|i| predicted[i].wrapping_sub(position[i])));
    // A close blinking player drops the lock but this turn still steers.
    if distance < 0x8000 && target_blinking(r, target) {
        r.set_u32(a + MODE, STRAIGHT);
    }
    if r.u32(a + MODE) == BIASED {
        aim[1] = aim[1].wrapping_add(0xa000);
        (distance, aim) = guidance(aim);
    }
    if *travel < distance {
        bank(r, world, a, aim);
    } else {
        *travel = distance;
        if distance < 8 {
            r.set_u32(a + MODE, STRAIGHT);
        } else {
            store_vector(r, a + MOTION, aim);
        }
    }
    Some(predicted)
}

fn clearance(r: Records<'_>, world: &impl Motion, a: u32, predicted: Option<Vec3>) {
    if r.u32(a + MODE) == BIASED {
        r.set_u32(a + MODE, TRACK);
    }
    let Some([x, _, z]) = predicted else {
        return;
    };
    let position = a + POSITION;
    let dx = (r.u32(position) as i32).wrapping_sub(x);
    let dz = (r.u32(position + 8) as i32).wrapping_sub(z);
    if distance2(dz, dx) <= 0x300 {
        return;
    }
    let floor = world.field_height(r, position);
    let y = r.u32(position + 4) as i32;
    if y.wrapping_sub(floor) < 0x800 {
        let speed = r.u32(a + SPEED) as i32;
        r.set_u32(position + 4, y.wrapping_add(0x200) as u32);
        r.set_u32(a + SPEED, (speed / 2) as u32);
        r.set_u32(a + MODE, BIASED);
    }
}

fn travel(r: Records<'_>, world: &impl Motion, shot: Actor, amount: i32, predicted: Option<Vec3>) {
    let a = shot.key();
    let to = step(vector(r, a + POSITION), vector(r, a + MOTION), amount);
    shot.shape().set_origin(r, to);
    if r.u8(a + SUBTYPE) == FIELD_SHOT {
        clearance(r, world, a, predicted);
    }
    let from = vector(r, a + PREVIOUS);
    let to = vector(r, a + POSITION);
    let stop = if let Some((_, point)) = world.trace(r, from, to) {
        point
    } else {
        let floor = world.floor(r, vector(r, a + POSITION));
        let current = vector(r, a + POSITION);
        if current[1] >= floor {
            return;
        }
        let previous = vector(r, a + PREVIOUS);
        from_fn(|i| previous[i].wrapping_add(current[i]) >> 1)
    };
    shot.shape().set_origin(r, stop);
    r.set_u16(a + HEALTH, u16::MAX);
}

fn orient(r: Records<'_>, shot: Actor, elapsed: i32) {
    let a = shot.key();
    let mut up = vector(r, a + BANK);
    up[1] = up[1].wrapping_add(0x20000);
    let forward = vector(r, a + MOTION);
    let frame = crate::geometry::facing(r, forward, coarse_cross(up, forward));
    let basis = if r.u8(a + OPTIONS) & 2 != 0 {
        let angle = r.u16(a + SPIN).wrapping_add((elapsed as u16) << 6) & 4095;
        r.set_u16(a + SPIN, angle);
        world_axes(r, 0, 0, i32::from(angle)).map(|column| rotate(&frame, column))
    } else {
        frame
    };
    shot.shape().set_basis(r, basis);
}

fn out_of_range(distance: i32, range: i16) -> bool {
    distance > i32::from(range) << 8
}

pub(super) fn advance(r: Records<'_>, world: &impl Guidance, shot: Actor, elapsed: i32) {
    let a = shot.key();
    if r.u32(a + MODE) == REACQUIRE {
        targets::reacquire(r, world, shot);
    }
    animate(r, world, shot, elapsed);
    SOURCE.refresh_owner(r, shot);
    let distance = separation(spawn(r, shot), vector(r, a + POSITION));
    if r.u8(a + SUBTYPE) == SPLIT && distance > 0x3000 {
        targets::split(r, world, shot);
    }
    // Launch callbacks can change the range before this test.
    if out_of_range(distance, r.u16(a + RANGE) as i16) {
        r.set_u16(a + HEALTH, u16::MAX);
    }
    if shot.health(r) >= 0 {
        store_vector(r, a + PREVIOUS, vector(r, a + POSITION));
        let mut amount = accelerate(r, a, elapsed);
        let mode = r.u32(a + MODE);
        let predicted = match mode {
            RISE => {
                lift(r, a);
                None
            }
            TRACK | BIASED => track(r, world, shot, elapsed, &mut amount),
            _ => None,
        };
        if mode <= BIASED {
            travel(r, world, shot, amount, predicted);
        }
    }
    orient(r, shot, elapsed);
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn every_signed_range_includes_its_exact_endpoint() {
        for range in i16::MIN..=i16::MAX {
            let end = i32::from(range) * 256;
            assert!(!out_of_range(end, range));
            assert!(!out_of_range(end - 1, range));
            assert!(out_of_range(end + 1, range));
        }
    }
    #[test]
    fn decay_halves_toward_zero_and_refills_only_once() {
        crate::records::fixture(0x490000, 65536, |r| {
            let a = 0x491000;
            for speed in [
                0i32,
                1,
                2,
                7,
                8,
                15,
                16,
                31,
                32,
                -1,
                -3,
                -5,
                -33,
                -34,
                -32769,
                0x55555555,
                i32::MIN,
                i32::MAX,
            ] {
                r.set_u32(a + SPEED, speed as u32);
                r.set_u16(a + TIMER, 0);
                age(r, a, 901);
                let reduced = i64::from(speed) / 2;
                assert_eq!(r.u32(a + SPEED), reduced as u32);
                assert_eq!(r.u16(a + NOMINAL), reduced.div_euclid(16) as u16);
                assert_eq!(r.u16(a + TIMER) as i16, -601);
            }
        });
    }

    // A shield affects damage and Sky Captain's scan. Close guided shots
    // react to the pilot's blink timer, independently of the shield.
    #[test]
    fn survey_lock_checks_blink_on_body_and_proxy() {
        use crate::actors::fields;
        const BODY: u32 = 0x10000;
        const CONTROL: u32 = 0x11000;
        const MODEL: u32 = 0x12000;
        crate::records::fixture(BODY, 0x10000, |r| {
            r.set_u8(BODY + fields::CLASS, 1);
            r.set_u32(BODY + pilots::BLOCK, CONTROL);
            r.set_u8(MODEL + fields::CLASS, PROXY);
            r.set_u32(MODEL + PROXY_OWNER, BODY);
            for (blink, shield, expected) in [
                (0, 0, false),
                (0, 1, false),
                (1, 0, true),
                (u16::MAX, 1, false),
            ] {
                r.set_u16(CONTROL + 804, blink);
                r.set_u16(CONTROL + 806, shield);
                for target in [BODY, MODEL] {
                    assert_eq!(
                        target_blinking(r, Actor::at(target).unwrap()),
                        expected,
                        "blink={blink} shield={shield} target={target:#x}"
                    );
                }
            }
        });
    }
}
