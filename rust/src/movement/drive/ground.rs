//! Both forms follow moving supports. Only a second consecutive visit
//! carries the rider, and only the horizontal position follows the platform.
use super::{
    Actor, BLOCKED, Driver, Ground, HISTORY, POSITION, Services, TRACTION, VELOCITY, Vec3, add,
    store_vector,
};
use crate::actors::pilots::SUPPORT;
use crate::geometry::{product, sincos};

const LAST_X: u32 = 0x50;
const LAST_Z: u32 = 0x54;
const LAST_YAW: u32 = 0x58;
const RIDER_X: u32 = 0x5c;
const RIDER_Z: u32 = 0x60;
use crate::terrain::level::{MAP_X, MAP_Z};

// Sample just above the center, leaving room for a small upward step.
pub(super) fn probe(mut point: Vec3) -> Vec3 {
    point[1] = point[1].wrapping_add(0xccc);
    point
}

pub(super) fn displacement(speed: i32) -> i32 {
    speed >> 8
}

impl Driver<'_> {
    pub(super) fn advance(&self) -> Vec3 {
        let previous = self.position();
        let base = self.body.key() + POSITION;
        for i in [0, 4, 8] {
            let speed = self.r.u32(self.pilot + VELOCITY + i) as i32;
            add(self.r, base + i, displacement(speed));
        }
        // The lower limit wins even when a narrow map inverts the limits.
        for (coord, limits) in [(base + 8, MAP_Z), (base, MAP_X)] {
            let value = self.r.u32(coord) as i32;
            let low = self.r.u32(limits).wrapping_add(2048) as i32;
            let high = self.r.u32(limits + 4).wrapping_sub(2048) as i32;
            if value < low {
                self.r.set_u32(coord, low as u32);
            } else if value > high {
                self.r.set_u32(coord, high as u32);
            }
        }
        previous
    }

    fn rotate_rider(&self, history: u32, yaw: u32) {
        let previous = self.r.u16(history + LAST_YAW) as i16;
        let turn = yaw.wrapping_sub(previous as u32);
        if turn == 0 {
            return;
        }
        self.face(self.heading().wrapping_add(turn as u16));
        let offset = |rider, platform| {
            self.r
                .u32(history + rider)
                .wrapping_sub(self.r.u32(history + platform)) as i32
        };
        let dx = offset(RIDER_X, LAST_X);
        let dz = offset(RIDER_Z, LAST_Z);
        let (sin, cos) = sincos(self.r, turn.wrapping_neg() as u16);
        let x = product(dx, cos).wrapping_sub(product(dz, sin));
        let z = product(dx, sin).wrapping_add(product(dz, cos));
        add(self.r, self.body.key() + POSITION, x.wrapping_sub(dx));
        add(self.r, self.body.key() + POSITION + 8, z.wrapping_sub(dz));
    }

    pub(super) fn carry(&self, world: &mut impl Services, support: Option<Actor>) {
        const UNSAMPLED: u32 = 9999;
        let current = self.body.key() + SUPPORT;
        let Some(platform) = support else {
            self.r.set_u32(current, 0);
            return;
        };
        let history = self.live() + HISTORY;
        let deck = platform.key() + POSITION;
        let rider = self.body.key() + POSITION;
        let mut yaw = UNSAMPLED;
        if self.r.u32(current) == platform.key() {
            for (axis, last) in [(0, LAST_X), (8, LAST_Z)] {
                let delta = self
                    .r
                    .u32(deck + axis)
                    .wrapping_sub(self.r.u32(history + last));
                add(self.r, rider + axis, delta as i32);
            }
            yaw = world.yaw(platform, platform.handler(self.r));
            self.rotate_rider(history, yaw);
        }
        self.r.set_u32(current, platform.key());
        self.r.set_u32(history + LAST_X, self.r.u32(deck));
        self.r.set_u32(history + LAST_Z, self.r.u32(deck + 8));
        // A platform returning the sentinel must be queried a second time.
        if yaw == UNSAMPLED {
            yaw = world.yaw(platform, platform.handler(self.r));
        }
        self.r.set_u16(history + LAST_YAW, yaw as u16);
        self.r.set_u32(history + RIDER_X, self.r.u32(rider));
        self.r.set_u32(history + RIDER_Z, self.r.u32(rider + 8));
    }

    pub(super) fn support(&self, world: &mut impl Services, floor: &Ground) {
        self.carry(world, floor.support);
        self.r.set_u8(self.live() + TRACTION, 0);
        self.r.set_u8(self.live() + BLOCKED, 0);
        self.surface(world, floor.material & !0xc0);
    }

    pub(super) fn retry(&self, world: &mut impl Services, previous: Vec3, material: u32) {
        store_vector(self.r, self.body.key() + POSITION, previous);
        self.surface(world, material & !0xc0);
        self.r.set_u32(self.pilot + VELOCITY, 0);
        self.r.set_u32(self.pilot + VELOCITY + 8, 0);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    #[test]
    fn platform_turns_read_the_previous_angle_as_a_signed_short() {
        fixture(0x480000, 0x50000, |r| {
            let actor = Actor::at(0x4b0000).unwrap();
            let history = 0x4b1000;
            let driver = Driver::new(r, actor);
            r.set_u16(0x48b8c8 + 2048, 32768);
            for previous in i16::MIN..=i16::MAX {
                r.set_u16(history + LAST_YAW, previous as u16);
                r.set_u16(actor.key() + super::super::HEADING, 256);
                driver.rotate_rider(history, 1024);
                assert_eq!(
                    i32::from(driver.heading()),
                    (1280 - i32::from(previous)).rem_euclid(4096)
                );
            }
            // Translate (110,210) to (120,213), then rotate its offset
            // from the old platform by a quarter turn.
            r.set_u32(history + LAST_YAW, 0);
            r.set_u32(history + LAST_X, 100);
            r.set_u32(history + LAST_Z, 200);
            r.set_u32(history + RIDER_X, 110);
            r.set_u32(history + RIDER_Z, 210);
            store_vector(r, actor.key() + POSITION, [120, 0, 213]);
            driver.rotate_rider(history, 1024);
            assert_eq!(driver.position(), [120, 0, 193]);
        });
    }
}
