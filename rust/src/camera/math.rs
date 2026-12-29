//! Camera angles use a signed 4096-unit turn. Integer division rounds
//! toward zero here, while fixed-point products round down.
use crate::geometry::{Vec3, guidance, product};
use core::array::from_fn;

fn signed_turn(angle: i32) -> i32 {
    (angle.wrapping_add(2048) & 4095) - 2048
}

pub(super) fn blend(from: i32, to: i32, steps: i32) -> i32 {
    let mut start = signed_turn(from);
    let target = signed_turn(to);
    let distance = target - start;
    if distance.abs() >= 2048 {
        start += distance.signum() * 4096;
    }
    let mut value = start;
    for _ in 0..steps {
        let next = (value * 31 + target) / 32;
        if next == value {
            break;
        }
        value = next;
    }
    // A stalled blend still turns by at least one unit per step.
    // The correction follows the original difference across the seam.
    if value == start && start != target {
        let amount = distance.abs().min(steps);
        value = value.wrapping_add(amount.wrapping_mul(distance.signum()));
    }
    value
}

pub(super) fn turn(from: i32, to: i32, limit: i32) -> i32 {
    if to > from {
        if to.wrapping_sub(from) <= limit {
            to
        } else {
            from.wrapping_add(limit)
        }
    } else if from.wrapping_sub(to) <= limit {
        to
    } else {
        from.wrapping_sub(limit)
    }
}

pub(super) fn turn_yaw(from: i32, to: i32, elapsed: i32) -> i32 {
    let from = signed_turn(from);
    let mut to = signed_turn(to);
    let difference = from - to;
    if difference >= 2048 {
        to += 4096;
    } else if difference <= -2048 {
        to -= 4096;
    }
    turn(from, to, (elapsed << 10) >> 8)
}

pub(super) fn eye_height(pitch: i32) -> i32 {
    // The shift narrows the signed pitch difference before division.
    let curve = 65536 + (330i32.wrapping_sub(pitch) << 16) / 600;
    let rise = 65536i32.wrapping_sub(product(curve, curve));
    0xd800i32.wrapping_add(rise << 1).max(0x9000)
}

pub(super) fn smooth_height(error: i32, old_speed: i32, elapsed: i32, steps: i32) -> (i32, i32) {
    if error == 0 {
        return (0, 0);
    }
    let scale = error << 3;
    let drive = product(scale, product(scale, scale)) / 8;
    let mut speed = if old_speed ^ drive < 0 { 0 } else { old_speed };
    if steps > 0 {
        speed = speed.wrapping_add(steps.wrapping_mul(drive));
    }
    let mut motion = (speed >> 14).wrapping_mul(elapsed);
    if motion.wrapping_abs() < 256 {
        motion = 0;
    }
    if error.wrapping_abs() < motion.wrapping_abs() {
        motion = error;
    }
    (speed, motion)
}

pub(super) fn step(point: Vec3, axis: Vec3, amount: i32) -> Vec3 {
    from_fn(|i| point[i].wrapping_add(product(axis[i], amount)))
}

pub(super) fn chase(current: Vec3, target: Vec3, elapsed: i32) -> Vec3 {
    let delta = from_fn(|i| target[i].wrapping_sub(current[i]));
    let (length, direction) = guidance(delta);
    let limit = (elapsed.wrapping_mul(5) << 8) >> 4;
    if length < limit {
        target
    } else {
        step(current, direction, limit)
    }
}

/// The radius uses the cotangent, so a nearly horizontal view places
/// the eye farther from the anchor. A zero denominator contributes zero.
pub(super) fn radius(vertical: i32, pitch: (i32, i32)) -> i32 {
    let (sine, cosine) = pitch;
    let divisor = sine.unsigned_abs() >> 1;
    let inverse = 0x8000_0000u32.checked_div(divisor).unwrap_or(0) as i32;
    let mut ratio = product(inverse, cosine.abs());
    if (cosine > 0) != (sine > 0) {
        ratio = ratio.wrapping_neg();
    }
    product(ratio, vertical).wrapping_abs()
}
