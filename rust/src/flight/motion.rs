//! Both aircraft share steering, landing and pose publication. Only the
//! ordinary aircraft alternates pursuit with a timed return to its patrol.
use super::{
    ANIMATION, Aircraft, Airspace, BANK, CADENCE, DIRECTION, FALLING, GOAL, HEIGHT, HOME_INTERVAL,
    LIMIT_X, LIMIT_Z, LOWER, LOWER_SCALE, MOVEMENT, MOVEMENT_TIMER, NORMAL, ORIGIN, POSITION,
    PROXIMITY, PURSUIT_INTERVAL, Query, RETREAT, RETURNING, RISING, SEARCH_FIELD, SEARCH_MODE,
    SEARCH_RANGE, SEARCH_TIMER, SEARCH_VALUE, SPEED, STEERING, Search, UPPER, UPPER_SCALE, Vec3,
    WAIT_RESET, countdown, playback, track, vector,
};
use crate::geometry::{coarse_cross, coarse_step, distance3, facing, normalize, product, smooth};
#[cfg(all(feature = "module-tests", not(test)))]
use crate::module_tests::flight as probe;
use core::array::from_fn;

// The sign of a wrapping difference selects the smaller magnitude.
// This differs from the captain's recovery range at i32::MIN.
fn ground_range([x, _, z]: Vec3) -> i32 {
    let (x, z) = (x.wrapping_abs(), z.wrapping_abs());
    let small = if x.wrapping_sub(z) < 0 { x } else { z };
    z.wrapping_sub(small >> 1).wrapping_add(x)
}

// Move the highest magnitude bit to bit 15 before steering and before
// clamping the pitch. Exact normalization comes after the pitch clamp.
fn cap(request: Vec3) -> Vec3 {
    let bit = 31 - distance3(request).leading_zeros().min(31);
    if bit > 15 {
        request.map(|v| v >> (bit - 15))
    } else {
        request.map(|v| v << (15 - bit))
    }
}

fn cruise(up: i32, speed: i32, elapsed: u32) -> i32 {
    let mut loss = 65536i32.wrapping_sub(up.wrapping_abs()).wrapping_mul(2);
    loss -= loss / 16;
    let factor = 512 - (loss >> 8);
    let step = speed.wrapping_mul(elapsed as i32) >> 8;
    factor.wrapping_mul(step) >> 9
}

fn within(position: i32, origin: i32, limit: i32) -> bool {
    (position.wrapping_sub(origin) >> 8).abs() <= limit
}

fn interval_delay(interval: u16, draw: u32) -> u16 {
    // The bonus uses the signed halfword, then a logical right shift.
    let bonus = (draw & 255).wrapping_mul(interval as i16 as u32) >> 10;
    interval.wrapping_add(bonus as u16)
}

impl Aircraft<'_> {
    pub fn home(self, world: &impl Airspace) {
        #[cfg(all(feature = "module-tests", not(test)))]
        probe::home(self.actor, false);
        if self.movement() != FALLING && !self.is_captain() {
            let a = self.key();
            self.r.set_u32(a + GOAL + 4, self.r.u32(a + ORIGIN + 4));
            for (axis, limit) in [(0, LIMIT_X), (8, LIMIT_Z)] {
                // Both the radius and the origin are live after each draw.
                let offset = (world.draw() & 2047) as i32 - 1024;
                let shift = (offset * self.half(limit)) >> 3;
                let point = self.word(ORIGIN + axis).wrapping_add(shift);
                self.r.set_u32(a + GOAL + axis, point as u32);
            }
        }
        #[cfg(all(feature = "module-tests", not(test)))]
        probe::home(self.actor, true);
    }

    fn retarget(self, world: &impl Airspace, elapsed: u32) {
        let (r, a) = (self.r, self.key());
        let search = if countdown(r, a + SEARCH_TIMER, elapsed) < 0 {
            r.set_u16(a + SEARCH_TIMER, 900 + (world.draw() & 511) as u16);
            let request = Query {
                field: r.u8(a + SEARCH_FIELD).into(),
                value: self.half(SEARCH_VALUE) as u32,
                mode: r.u8(a + SEARCH_MODE).into(),
                range: (self.half(SEARCH_RANGE) << 4) as u32,
                cutoff: 0xffff_0000,
                prefer_priority: 0,
            };
            Search::Completed(world.find(self.actor, request))
        } else {
            Search::Waiting
        };
        track(r, self.actor, search, |_| self.home(world));

        // A lost target and expired pursuit can choose two goals this tick.
        if !matches!(self.movement(), NORMAL | RETURNING)
            || countdown(r, a + MOVEMENT_TIMER, elapsed) >= 0
        {
            return;
        }
        let interval = if self.movement() == NORMAL {
            self.home(world);
            r.set_u8(a + MOVEMENT, RETURNING);
            r.u16(a + HOME_INTERVAL)
        } else {
            r.set_u8(a + MOVEMENT, NORMAL);
            r.u16(a + PURSUIT_INTERVAL)
        };
        r.set_u16(a + MOVEMENT_TIMER, interval_delay(interval, world.draw()));
    }

    fn destination(self, world: &impl Airspace) -> Vec3 {
        if self.movement() != NORMAL {
            return self.point(GOAL);
        }
        let (r, a) = (self.r, self.key());
        let inside = |axis, limit| {
            within(
                self.word(POSITION + axis),
                self.word(ORIGIN + axis),
                self.half(limit),
            )
        };
        if !self.is_captain() && (!inside(0, LIMIT_X) || !inside(8, LIMIT_Z)) {
            self.home(world);
            let goal = self.point(GOAL);
            if !self.is_captain() {
                r.set_u8(a + MOVEMENT, RETURNING);
                r.set_u16(a + MOVEMENT_TIMER, 1200 + (world.draw() & 2047) as u16);
            }
            return goal;
        }
        if let Some(target) = self.course() {
            return vector(r, target.key() + POSITION);
        }
        let goal = self.point(GOAL);
        if !self.is_captain() {
            r.set_u8(a + MOVEMENT, RETURNING);
            r.set_u16(
                a + MOVEMENT_TIMER,
                self.half(HOME_INTERVAL).max(1200) as u16,
            );
        }
        goal
    }

    fn vertical(self, floor: i32) -> i32 {
        const MAX_LIFT: i32 = 6144;
        let preferred = floor.wrapping_add(self.half(HEIGHT) << 4);
        let y = self.word(POSITION + 4);
        let scale = if y < preferred {
            if y <= floor.wrapping_add(self.half(LOWER) << 4) {
                return MAX_LIFT;
            }
            self.word(LOWER_SCALE)
        } else {
            if y >= floor.wrapping_add(self.half(UPPER) << 4) {
                return -MAX_LIFT;
            }
            self.word(UPPER_SCALE)
        };
        let fraction = product(scale, preferred.wrapping_sub(y));
        let lift = fraction.wrapping_mul(MAX_LIFT) >> 16;
        if lift.wrapping_abs() <= 512 { 0 } else { lift }
    }

    fn steer(self, world: &impl Airspace, elapsed: u32) -> (Vec3, i32) {
        let target = self.destination(world);
        let position = self.point(POSITION);
        let mut command = from_fn(|i| target[i].wrapping_sub(position[i]));
        let ordinary = !self.is_captain();
        let timer = self.key() + RETREAT;
        if ordinary && self.half(RETREAT) > 0 {
            countdown(self.r, timer, elapsed);
        }
        if ground_range(command) >> 4 < self.half(PROXIMITY) || self.half(RETREAT) > 0 {
            command[0] = command[0].wrapping_neg();
            command[2] = command[2].wrapping_neg();
            if ordinary && self.half(RETREAT) <= 0 {
                self.r.set_u16(timer, 150 + (world.draw() & 127) as u16);
            }
        }
        command[1] = 0;
        #[cfg(all(feature = "module-tests", not(test)))]
        probe::command(self.actor, Some(&target), &command);
        command = cap(command);
        let steering = self.half(STEERING).wrapping_mul(elapsed as i32) >> 3;
        let ground = world.height(self.key() + POSITION);
        let floor = ground.wrapping_add(self.half(108) << 4);
        command = command.map(|v| product(v, steering));
        command[1] = self.vertical(floor);
        (command, floor)
    }

    fn turn(self, command: Vec3) {
        // Smoothing rounds down, but both losses truncate toward zero.
        let mut bank = smooth(self.point(BANK), command);
        bank[1] -= bank[1] / 4;
        self.store(BANK, bank);
        let old = self.point(DIRECTION);
        let mut dir = from_fn(|i| old[i].wrapping_add(command[i]));
        dir[1] -= dir[1] / 8;
        self.store(DIRECTION, cap(dir));
        #[cfg(all(feature = "module-tests", not(test)))]
        probe::command(self.actor, None, &command);
        let mut dir = self.point(DIRECTION);
        dir[1] = dir[1].clamp(-32768, 32768);
        self.store(DIRECTION, normalize(self.r, dir));
    }

    fn travel(self, world: &impl Airspace, elapsed: u32, floor: i32) -> Vec3 {
        let advance = cruise(self.word(60), self.word(SPEED), elapsed);
        let direction = self.point(DIRECTION);
        let mut position = self.point(POSITION);
        for (coordinate, axis) in position.iter_mut().zip(direction) {
            *coordinate = coordinate.wrapping_add(product(axis, advance));
        }
        position[1] = position[1].max(floor);
        self.store(POSITION, position);

        // Fire from the new position with the previous pose. Any change
        // to the bank during the weapon update affects this tick's pose.
        if (self.is_captain() || self.movement() == NORMAL) && self.word(CADENCE) != 0 {
            world.service(self.key() + CADENCE, elapsed, self.actor);
        }
        let mut up = self.point(BANK);
        up[1] = up[1].wrapping_add(0x2000);
        up
    }

    fn fall(self, world: &impl Airspace, elapsed: u32) -> Option<Vec3> {
        let ground = world.floor(self.key() + POSITION);
        let floor = ground.wrapping_add(self.actor.shape().volume_radius(self.r) >> 1);
        if self.word(POSITION + 4) <= floor {
            if self.is_captain() {
                self.land(world);
            }
            self.r.set_u8(self.key() + MOVEMENT, WAIT_RESET);
            return None;
        }
        self.store(BANK, coarse_step(self.point(BANK), self.point(GOAL), -1024));
        let drop = (3 - (world.draw() & 15) as i32) << 9;
        let mut bank = self.point(BANK);
        bank[1] = bank[1].wrapping_add(drop);
        self.store(BANK, bank);
        let speed = (elapsed << 8) as i32;
        let goal = coarse_step(self.point(GOAL), bank, speed);
        self.store(GOAL, goal);
        self.store(POSITION, coarse_step(self.point(POSITION), goal, speed));
        let mut up = self.point(56);
        up[1] = up[1].wrapping_add(0x2000);
        self.store(DIRECTION, normalize(self.r, goal));
        Some(up)
    }

    fn rise(self, world: &impl Airspace, elapsed: u32) {
        let step = self.word(SPEED).wrapping_mul(elapsed as i32) >> 9;
        let y = self.word(POSITION + 4).wrapping_add(step);
        self.r.set_u32(self.key() + POSITION + 4, y as u32);
        let ground = world.height(self.key() + POSITION);
        let floor = ground.wrapping_add(self.half(108) << 4);
        if self.word(POSITION + 4).wrapping_sub(floor) > self.half(HEIGHT) << 4 {
            self.r.set_u8(self.key() + MOVEMENT, NORMAL);
        }
    }

    pub fn update(self, world: &impl Airspace, elapsed: u32) {
        #[cfg(all(feature = "module-tests", not(test)))]
        probe::step(self.actor, elapsed);
        let (r, a) = (self.r, self.key());
        if self.clips() != 0 {
            playback::Playback(a + ANIMATION).step(r, Some(self.actor), elapsed, 0);
            let frame = self.half(ANIMATION + 12);
            playback::bounds(r, self.actor.shape().key(), frame as u32);
        }
        if !self.is_captain() {
            self.retarget(world, elapsed);
        }
        let up = match self.movement() {
            WAIT_RESET => {
                if !self.is_captain() {
                    r.set_u16(a + 28, u16::MAX);
                }
                return;
            }
            FALLING => {
                let Some(up) = self.fall(world, elapsed) else {
                    return;
                };
                up
            }
            RISING => {
                self.rise(world, elapsed);
                [0, 65536, 0]
            }
            _ => {
                let (command, floor) = self.steer(world, elapsed);
                self.turn(command);
                self.travel(world, elapsed, floor)
            }
        };
        #[cfg(all(feature = "module-tests", not(test)))]
        probe::up(self.actor, &up);
        let forward = self.point(DIRECTION);
        let shape = self.actor.shape();
        shape.set_basis(r, facing(r, forward, coarse_cross(up, forward)));
        shape.refresh_center(r);
    }

    /// The death message can either start a fall, preserve an existing
    /// fall or forward to the common actor handler.
    pub fn stop(self, world: &impl Airspace) -> bool {
        match self.movement() {
            WAIT_RESET => return false,
            FALLING => return true,
            _ => (),
        }
        if !self.is_captain() && world.draw() & 15 >= 10 {
            if !self.is_captain() {
                return false;
            }
            self.r.set_u8(self.key() + MOVEMENT, WAIT_RESET);
            return true;
        }
        let velocity = self.point(DIRECTION).map(|v| product(v, self.word(SPEED)));
        self.r.set_u8(self.key() + MOVEMENT, FALLING);
        self.store(GOAL, velocity);
        for axis in [0, 4, 8] {
            let kick = (world.draw() & 4095).wrapping_sub(2048);
            self.r.set_u32(self.key() + BANK + axis, kick);
        }
        true
    }
}

#[cfg(test)]
mod tests;
