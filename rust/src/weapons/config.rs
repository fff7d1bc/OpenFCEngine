//! Two kinds of mission record feed the weapon systems. An actor row has
//! one shot specification. A player row has primary and boost variants.
//! Both finish with four resource keys resolved in file order.

use super::{
    RATE,
    ammo::{self, Bank},
    cadence,
};
use crate::{catalogue::definitions::ActorResource, records::Records};

const PAYLOAD: u32 = 20;
const ACCELERATION: u32 = 20;
const MINE_LIFETIME: u32 = 24;
const FIRE_REFERENCES: u32 = 32;

/// Convert the signed file fields before replacing their stored halfwords.
/// Division here rounds toward zero, including for negative acceleration.
fn scale(r: Records<'_>, row: u32, timers: [u32; 2]) {
    let get = |field| r.u16(row + field) as i16;
    r.set_u16(row + RATE, (get(RATE) / 300) as u16);
    r.set_u16(
        row + ACCELERATION,
        (i32::from(get(ACCELERATION)) * 256 / 300) as u16,
    );
    for field in [MINE_LIFETIME, timers[0], timers[1]] {
        r.set_u16(row + field, cadence::period(get(field)));
    }
}

fn bind(r: Records<'_>, dest: u32, table: u32, find: impl Fn(u32, u32) -> u32) {
    for index in 0..4 {
        let pair = table + 4 + 8 * index;
        let key = r.u32(pair + 4);
        let entry = if key == 0 { 0 } else { find(r.u32(pair), key) };
        r.set_u32(dest + 4 * index, entry);
    }
}

pub fn fc_load_actor_fire_config(
    r: Records<'_>,
    actor: &ActorResource,
    find: impl Fn(u32, u32) -> u32,
) -> bool {
    let count = r.u32(cadence::COUNT);
    let limit = (cadence::COUNT - cadence::TABLE) / cadence::BYTES;
    if count >= limit || actor.bytes < PAYLOAD + FIRE_REFERENCES || actor.count < 4 {
        return false;
    }
    let row = cadence::TABLE + count * cadence::BYTES;
    r.set_u32(cadence::COUNT, count + 1);
    r.copy(actor.definition + PAYLOAD, row, FIRE_REFERENCES as usize);
    scale(r, row, [cadence::REST_TIME, cadence::SHOT_TIME]);
    bind(r, row + FIRE_REFERENCES, actor.references, find);
    true
}

pub fn fc_load_player_weapon(
    r: Records<'_>,
    actor: &ActorResource,
    find: impl Fn(u32, u32) -> u32,
) -> bool {
    let count = r.u32(ammo::COUNT);
    // Some missions supply more weapons than the six active definitions.
    if count >= ammo::LIMIT {
        return true;
    }
    if actor.bytes < PAYLOAD + ammo::DESCRIPTOR || actor.count < 4 {
        return false;
    }
    let row = ammo::TABLE + count * ammo::ROW_BYTES;
    r.set_u32(ammo::COUNT, count + 1);
    r.copy(actor.definition + PAYLOAD, row, ammo::DESCRIPTOR as usize);
    for bank in [Bank::Primary, Bank::Boost] {
        scale(r, bank.variant(row), [ammo::INTERVAL, ammo::RELOAD]);
    }
    bind(r, row + ammo::DESCRIPTOR, actor.references, find);
    true
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn signed_mission_units_truncate_toward_zero_then_narrow_to_a_halfword() {
        let row = 0x10000;
        fixture(row, 32, |r| {
            for value in i16::MIN..=i16::MAX {
                for key in [RATE, ACCELERATION, MINE_LIFETIME, 8, 10] {
                    r.set_u16(row + key, value as u16);
                }
                scale(r, row, [8, 10]);
                let converted = |shift, divisor| {
                    let scaled: i32 = (i32::from(value).abs() << shift) / divisor;
                    (i32::from(value).signum() * scaled) as u16
                };
                assert_eq!(r.u16(row + RATE), converted(0, 300));
                assert_eq!(r.u16(row + ACCELERATION), converted(8, 300));
                for key in [MINE_LIFETIME, 8, 10] {
                    assert_eq!(r.u16(row + key), converted(12, 218));
                }
            }
        });
    }
}
