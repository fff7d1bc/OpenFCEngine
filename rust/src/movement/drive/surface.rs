//! Floor tags can carry a player, alter traction, force a change of
//! form or cause a hit. Vertical landing damage is independent of the tag.
use super::{
    AIRBORNE, BLOCKED, Driver, FORM, INDEX, LOST, MAX_HEALTH, POSITION, REQUESTED_FORM, Services,
    TRACTION, add,
};
use crate::actors::{SESSION, pilots::SHIELD};
use crate::geometry::{product, root_q16};

use crate::mission::{codes::OVERRIDE, loadout};
const DAMAGE: u32 = 0x48c290;

pub(super) fn deflect(heading: u16, surface: u8) -> u16 {
    // At most eight angle units per step. On the first diagonal the
    // target just below zero is -1, even though a full turn is 4096.
    let h = i32::from(heading as i16);
    let target: i32 = match surface {
        1 if h < 1024 => 0,
        1 if h <= 3072 => 2048,
        1 => 4096,
        2 if h < 2048 => 1024,
        2 => 3072,
        3 if h < 512 => -1,
        3 if h <= 2560 => 1536,
        3 => 3584,
        4 if h < 1536 => 512,
        4 if h <= 3584 => 2560,
        4 => 4096,
        _ => 0,
    };
    (h + (target - h).clamp(-8, 8)) as u16
}

fn landing_fraction(speed: i32) -> i32 {
    // Clamp speed before quantizing the excess in steps of 1/512.
    let excess = (speed.min(0x300000) - 0x93333).max(0);
    let scale = ((excess << 9) / 0x2cccd) << 7;
    match scale {
        ..=0x8000 => product(0x9cc4, scale),
        0x8001..=0xc000 => product(0xddb3, product(scale, root_q16(scale as u32) as i32)),
        _ => product(scale, scale),
    }
}

impl Driver<'_> {
    fn difficulty(&self, slot: u8) -> u32 {
        loadout::difficulty(self.r, self.r.u32(SESSION), slot)
    }

    fn damage_overridden(&self, slot: u8) -> bool {
        self.r
            .u8(OVERRIDE.wrapping_add_signed(i32::from(slot as i8)))
            != 0
    }

    pub(super) fn landing_damage(&self, speed: i32) -> u32 {
        if speed <= 0x93333 {
            return 0;
        }
        let health = i32::from(self.r.u16(self.body.key() + MAX_HEALTH) as i16);
        let units = product(health, landing_fraction(speed)).wrapping_mul(100);
        (match self.difficulty(self.body.player_slot(self.r)) {
            loadout::HARD => units / 100,
            loadout::NORMAL => units / 125,
            loadout::EASY => units / 150,
            loadout::PROTECTED => 0,
            _ => units,
        }) as u32
    }

    fn request_hover(&self) {
        self.r.set_u8(self.live() + BLOCKED, 1);
        let pilot = self.live();
        let slot = self.r.u8(pilot + INDEX);
        if self.r.u8(pilot + FORM) != 0 {
            return;
        }
        if self.difficulty(slot) == loadout::HARD && !self.damage_overridden(slot) {
            self.r.set_u8(pilot + LOST, 1);
            self.r.set_u16(self.live() + SHIELD, 0);
        } else {
            self.r.set_u8(pilot + REQUESTED_FORM, 1);
        }
    }

    fn hazard(&self, tag: u32) -> u16 {
        let pilot = self.live();
        let slot = self.r.u8(pilot + INDEX);
        if self.damage_overridden(slot) || (tag == 14 && slot != 0) || (tag == 15 && slot != 1) {
            return 0;
        }
        if tag == 2 {
            return 10000;
        }
        // Each form has ten signed damage entries for tags 6 through 15.
        let form = i32::from(self.r.u8(pilot + FORM) as i8);
        let amount = self.r.u8(DAMAGE.wrapping_add_signed(10 * form) + (tag - 6)) as i8;
        if amount < 0 { 10000 } else { amount as u16 }
    }

    pub fn surface(&self, world: &mut impl Services, tag: u32) {
        if tag == 0 || self.flags() & AIRBORNE != 0 {
            return;
        }
        let mut traction = 0;
        match tag {
            1 => self.request_hover(),
            3..=5 => traction = [2, 1, 3][(tag - 3) as usize],
            2 | 6..=15 => {
                let amount = self.hazard(tag);
                if amount != 0 {
                    world.impact(self.body, tag.wrapping_sub(100), amount);
                }
            }
            32..=47 => {
                // Conveyors encode axis and sign independently of facing.
                const BELTS: [(u32, i32); 16] = [
                    (8, 512),
                    (8, 1024),
                    (8, -512),
                    (8, -1024),
                    (0, 512),
                    (0, 1024),
                    (0, -512),
                    (0, -1024),
                    (8, 146),
                    (8, -146),
                    (0, 146),
                    (0, -146),
                    (8, 292),
                    (8, -292),
                    (0, 292),
                    (0, -292),
                ];
                let (axis, delta) = BELTS[(tag - 32) as usize];
                add(self.r, self.body.key() + POSITION + axis, delta);
            }
            _ => {}
        }
        // The impact handler can replace the pilot.
        self.r.set_u8(self.live() + TRACTION, traction);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{
        actors::{Actor, pilots::BLOCK},
        records::fixture,
    };

    #[test]
    fn seat_landing_damage_keeps_the_unscaled_fallback() {
        fixture(0x500000, 0x20000, |r| {
            let actor = Actor::at(0x500000).unwrap();
            let pilot = 0x501000;
            let session = 0x502000;
            r.set_u32(actor.key() + BLOCK, pilot);
            r.set_u16(actor.key() + MAX_HEALTH, 101);
            r.set_u32(SESSION, session);
            r.set_u32(session + 8, 1);
            let driver = Driver::new(r, actor);
            // At this speed the landing fraction is exactly one. Hard,
            // Normal and Easy use different divisors. Unknown options leave
            // the intermediate hundredths intact.
            let speed = 0x93333 + 0x2cccd;
            for (slot, option, expected) in [
                (0, 3, 80),
                (1, 0, 101),
                (1, 2, 67),
                (1, 3, 0),
                (2, 0x101, 10100),
                (255, 2, 67),
            ] {
                r.set_u8(pilot + INDEX, slot);
                r.set_u32(session + 152, option);
                assert_eq!(driver.landing_damage(speed), expected);
            }
        });
    }
}
