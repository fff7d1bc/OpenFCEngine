//! The lobbed trajectory uses the high root. Target leading is a separate
//! discrete search and retains half a motion step in the final aim.
use crate::geometry::{Vec3, heading, normalize, planar, product, root_q16, sincos};
use crate::records::Records;
use crate::weapons::{Prediction, separation};
use core::array::from_fn;

fn reciprocal(half: i32) -> i32 {
    0x8000_0000u32.checked_div(half as u32).unwrap_or(0) as i32
}

fn tangent(speed: i32, gravity: i32, distance: i32, height: i32) -> i32 {
    let square = product(speed, speed);
    let force = product(distance, gravity);
    // Truncate the signed coefficient toward zero. The reciprocals on
    // either side instead round down before the unsigned division.
    let coefficient = product(force, reciprocal(square >> 1)) / 2;
    let ratio = product(reciprocal(distance >> 1), height.wrapping_abs());
    let term = if height < 0 {
        coefficient.wrapping_sub(ratio)
    } else {
        coefficient.wrapping_add(ratio)
    };
    let delta = 0x4000i32.wrapping_sub(product(term, coefficient)) << 2;
    let root = root_q16(delta.max(0) as u32) as i32;
    let twice = coefficient << 1;
    let slope = product(reciprocal(twice.wrapping_abs() >> 1), root + 65536);
    if twice > 0 {
        slope
    } else {
        slope.wrapping_neg()
    }
}

pub fn arc(r: Records<'_>, speed: i32, origin: Vec3, target: Vec3, gravity: i32) -> Vec3 {
    let [x, y, z]: Vec3 = from_fn(|i| target[i].wrapping_sub(origin[i]));
    let (distance, [dx, dz]) = planar([x, z]);
    let speed = speed.wrapping_mul(300);
    let slope = tangent(speed, gravity, distance.max(2), y);
    let angle = heading(r, 65536, slope) >> 12;
    let (sine, cosine) = sincos(r, angle as u16);
    let scale = |component: i32| (component >> 2).wrapping_mul(speed >> 2) >> 12;
    let horizontal = scale(cosine.abs());
    [
        product(dx, horizontal),
        scale(sine),
        product(dz, horizontal),
    ]
}

pub fn lead(r: Records<'_>, prediction: Prediction) -> Vec3 {
    let Prediction {
        origin,
        point: mut target,
        direction,
        speed,
        reach,
        motion,
    } = prediction;
    let count = if motion << 4 < speed { 1 } else { 9 };
    let step = direction.map(|value| value.wrapping_mul(motion) >> 10);
    let mut covered = 0i32;
    for _ in 0..count {
        covered = covered.wrapping_add(speed << 6);
        target = from_fn(|i| target[i].wrapping_add(step[i]));
        if separation(target, origin) <= covered || covered >= reach {
            break;
        }
    }
    let aim = from_fn(|i| target[i].wrapping_sub(origin[i]).wrapping_sub(step[i] >> 1));
    normalize(r, aim)
}
