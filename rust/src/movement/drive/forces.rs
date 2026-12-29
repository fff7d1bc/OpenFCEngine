//! Input and slope forces use signed 16.16 units. A push left by the
//! previous step changes both the current force and the old velocity.
use super::{
    AIRBORNE, Driver, FACING, FORM, Mode, NORMAL, PLAYER_COUNT, POSITION, PUSH, TRACTION, VELOCITY,
    Vec3, controls::Turn, store_vector, vector,
};
use crate::actors::SESSION;
use crate::actors::SESSION_MODE;
use crate::geometry::{distance2, dot, largest, normalize, planar, product};

const GRAVITY: i32 = 0x9800;
const FALL_LIMIT: i32 = -0xc0000;
pub(crate) const SEPARATION: u32 = 0x50e368;

pub(super) fn thrust([x, _, z]: Vec3, speed: i32, lateral: bool, diagonal: Turn) -> Vec3 {
    let (x, z, speed) = if lateral {
        (z, x.wrapping_neg(), speed)
    } else if diagonal != Turn::Neither {
        // 181/256 compensates for the length of a diagonal. Reverse
        // travel flips the forward vector while keeping the requested side.
        let speed = speed.wrapping_mul(181) / 256;
        if (speed > 0) != (diagonal == Turn::Right) {
            (x.wrapping_sub(z), z.wrapping_add(x), speed)
        } else {
            (x.wrapping_add(z), z.wrapping_sub(x), speed)
        }
    } else {
        (x, z, speed)
    };
    [product(x, speed), 0, product(z, speed)]
}

pub(super) fn accelerated(mut velocity: Vec3, force: Vec3) -> Vec3 {
    for i in 0..3 {
        velocity[i] = velocity[i].wrapping_add(force[i]);
    }
    velocity[1] = velocity[1].max(FALL_LIMIT);
    velocity
}

fn slope(normal: Vec3, surface: i32, hover: bool) -> (Vec3, i32) {
    // Hover begins reacting earlier, but has a softer cubic ramp.
    let (length, direction) = planar([normal[0], normal[2]]);
    let (threshold, gain) = if hover { (0x4000, 32) } else { (0x4ccc, 40) };
    let excess = (length - threshold).max(0);
    let strength = product(product(excess, excess), excess).wrapping_mul(gain);
    let adjustment = if surface == 0 { 0 } else { 4 - surface };
    let [x, z] = direction.map(|d| {
        let v = product(d, strength);
        v.wrapping_add(v.wrapping_mul(adjustment) / 4)
    });
    let y = if normal[1] > 0xd999 {
        65536
    } else {
        normal[1].max(0) + 0x2666
    };
    let support = product(y, GRAVITY);
    let drag = if adjustment == 0 {
        -0x6000
    } else {
        ((-3 * adjustment) << 13) / 32
    };
    ([x, y, z].map(|v| product(support, v)), drag >> 2)
}

impl Driver<'_> {
    pub(super) fn thrust(&self, speed: i32, lateral: bool, diagonal: Turn) -> Vec3 {
        if self.r.u32(PLAYER_COUNT) == 2 && self.r.u32(self.r.u32(SESSION) + SESSION_MODE) == 0 {
            let slot = self.body.player_slot(self.r) as i8 as u32;
            let other = self.r.player_key(1u32.wrapping_sub(slot));
            let delta = |axis| {
                self.r
                    .u32(other + POSITION + axis)
                    .wrapping_sub(self.r.u32(self.body.key() + POSITION + axis))
                    as i32
            };
            self.r
                .set_u32(SEPARATION, distance2(delta(0), delta(8)) as u32);
        }
        thrust(
            vector(self.r, self.body.key() + FACING),
            speed,
            lateral,
            diagonal,
        )
    }

    pub(super) fn walk_force(&self, mut force: Vec3) -> Vec3 {
        let surface = self.traction();
        if surface != 0 {
            for axis in [0, 2] {
                force[axis] = force[axis].wrapping_mul(5 * surface) / 128;
            }
        }
        let pilot = self.live();
        let velocity = vector(self.r, pilot + VELOCITY);
        let jumping = matches!(
            self.mode(),
            Mode::LAUNCH | Mode::RISE | Mode::RUN_RISE | Mode::FAST_LAUNCH
        );
        if jumping || self.flags() & AIRBORNE != 0 {
            for axis in [0, 2] {
                force[axis] = force[axis].wrapping_sub(product(velocity[axis], 0x666));
            }
        } else {
            let (support, drag) = slope(vector(self.r, pilot + NORMAL), surface, false);
            for axis in [0, 2] {
                let friction = (velocity[axis] >> 2).wrapping_mul(drag) >> 12;
                force[axis] = force[axis]
                    .wrapping_add(support[axis])
                    .wrapping_add(friction);
            }
            // Keep the 32-bit intermediate before the final shift.
            let vertical = ((velocity[1] >> 2).wrapping_mul(-3) << 11) >> 12;
            force[1] = force[1].wrapping_add(support[1]).wrapping_add(vertical);
        }
        force[1] = force[1].wrapping_sub(GRAVITY);
        force
    }

    pub(super) fn hover_force(&self, mut force: Vec3, drag: i32, airborne: bool) -> Vec3 {
        let velocity = self.velocity();
        if !airborne {
            let (support, _) = slope(self.normal(), 0, true);
            for i in 0..3 {
                force[i] = force[i].wrapping_add(support[i]);
            }
            force[1] = force[1].wrapping_sub(product(drag, velocity[1]));
        }
        for axis in [0, 2] {
            force[axis] = force[axis].wrapping_sub(product(drag, velocity[axis]));
        }
        force[1] = force[1].wrapping_sub(GRAVITY);
        force
    }

    pub(super) fn consume(&self, force: &mut Vec3) -> bool {
        let pilot = self.live();
        let pending = pilot + PUSH;
        let mut push = vector(self.r, pending);
        if push == [0; 3] {
            return false;
        }
        // Airborne reduction rounds down and changes the vector that
        // will be normalized. Form and traction only halve its contribution.
        if self.flags() & AIRBORNE != 0 {
            push = push.map(|v| v >> 1);
            store_vector(self.r, pending, push);
        }
        let live = self.live();
        let reduce = self.r.u8(live + FORM) != 0 || self.r.u8(live + TRACTION) != 0;
        for i in 0..3 {
            force[i] = force[i].wrapping_add(push[i] >> u32::from(reduce));
        }
        let direction = normalize(self.r, push);
        let key = pilot + VELOCITY;
        let velocity = vector(self.r, key);
        let correction = dot(direction, velocity).wrapping_neg();
        let mut remainder = [0; 3];
        for i in 0..3 {
            let tangential = velocity[i].wrapping_add(product(direction[i], correction));
            // Loss is signed division toward zero, even for small negatives.
            remainder[i] = tangential - tangential / 8;
        }
        if remainder[1] > 256 {
            remainder[1] = 0;
        }
        store_vector(self.r, key, remainder);
        store_vector(self.r, pending, [0; 3]);
        true
    }

    pub(super) fn integrate(&self, mut force: Vec3, brake: bool, hover: bool) {
        #[cfg(all(feature = "module-tests", not(test)))]
        {
            let key = self.live() + PUSH;
            crate::module_tests::contacts::observe(
                4,
                self.r.u32(key),
                self.r.u32(key + 8),
                self.body.key(),
            );
        }
        let pushed = self.consume(&mut force);
        #[cfg(all(feature = "module-tests", not(test)))]
        crate::module_tests::contacts::observe(
            5,
            u32::from(pushed),
            force[0] as u32,
            force[2] as u32,
        );

        let mut velocity = accelerated(self.velocity(), force);
        if hover {
            const LIMIT: i32 = 0x92147;
            let (speed, direction) = planar([velocity[0], velocity[2]]);
            if speed > LIMIT {
                [velocity[0], velocity[2]] = direction.map(|v| product(v, LIMIT));
            }
        }
        if brake && !pushed {
            let threshold = if hover {
                0x2000
            } else {
                match self.traction() {
                    0 => 0x8000,
                    factor => 512 * factor,
                }
            };
            if largest(velocity) < threshold {
                velocity = [0; 3];
            }
        }
        store_vector(self.r, self.pilot + VELOCITY, velocity);
    }
}
