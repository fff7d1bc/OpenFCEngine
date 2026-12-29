//! Csac keeps the condition and action programs inline. An accepted
//! template stays in the registry until the mission releases descriptors.

use super::{ACTION, CONDITION, DESCRIPTOR, LIVE, PERIOD, REQUEST, TABLE, TEMPLATE, TIME};
use crate::{
    catalogue::{actors, definitions::ActorResource, descriptors},
    records::Records,
};

const PROGRAMS: u32 = 56;
// Level setup allocates 0x204 bytes, one count followed by 128 keys.
const LIMIT: u32 = (0x204 - 4) / 4;

fn prepare_period(r: Records<'_>, order: u32, draw: impl FnOnce() -> u32) {
    // Scale in the stored halfword first. A negative scaled period uses a
    // fixed delay. Zero still advances the shared stream.
    let period = (r.u16(order + PERIOD) as i16).wrapping_mul(5);
    let ticks = period.unsigned_abs();
    r.set_u16(order + LIVE, 0);
    r.set_u16(order + PERIOD, ticks);
    let delay = if period < 0 {
        ticks
    } else {
        draw().checked_rem(u32::from(ticks)).unwrap_or(0) as u16
    };
    r.set_u16(order + TIME, delay);
}

pub fn install(r: Records<'_>, item: u32, draw: impl FnOnce() -> u32) -> Option<()> {
    let actor = ActorResource::read(r, item)?;
    let order = actor.order;
    if order == 0 || actor.references == 0 || !r.readable(item, PROGRAMS as usize) {
        return None;
    }
    let condition = item + PROGRAMS;
    let action = condition.checked_add(r.u32(item + 48))?;
    if action.checked_add(r.u32(item + 52))? > r.u32(item) {
        return None;
    }
    let table = r.u32(TABLE);
    let count = r.u32(table);
    if count >= LIMIT {
        return None;
    }

    descriptors::add(r, item);
    r.set_u32(table + 4 + 4 * count, item);
    r.set_u32(table, count + 1);
    r.set_u32(item + DESCRIPTOR, order);
    r.set_u32(item + 8, 0);
    prepare_period(r, order, draw);
    r.set_u32(order + CONDITION, condition);
    r.set_u32(order + ACTION, action);
    r.set_u32(order + TEMPLATE, actor.definition);
    r.set_u32(order + REQUEST + 4, actor.resolve(r));
    let class = u32::from(r.u8(actor.definition + 4));
    r.set_u32(order + REQUEST, actors::lookup(class));
    r.set_u32(order + REQUEST + 12, item);
    Some(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn registration_precedes_the_draw_but_reference_binding_follows_it() {
        let item = 0x4a0000;
        let table = item + 0x1000;
        let order = item + 64;
        let links = order + 48;
        let definition = links + 20;
        fixture(item, 65536, |r| {
            r.set_u32(TABLE, table);
            r.set_u32(item, order);
            r.set_u32(item + 32, 84);
            r.set_u32(item + descriptors::ID, 7);
            for (key, tag, span) in [
                (order, *b"tSAC", 48),
                (links, *b"aRSL", 20),
                (definition, *b"tACT", 16),
            ] {
                r.set_u32(key, u32::from_be_bytes(tag));
                r.set_u32(key + 4, span);
                r.set_u32(key + 8, 7);
            }
            r.set_u32(links + 16, 7);
            r.set_u8(definition + 12, 8);
            install(r, item, || {
                assert_eq!((r.u32(table), r.u32(table + 4)), (1, item));
                assert_eq!(r.u32(item + DESCRIPTOR), order);
                assert_eq!(r.u32(links + 16), 7);
                11
            })
            .unwrap();
            assert_eq!(r.u32(links + 16), item);
            assert_eq!(r.u32(order + REQUEST), crate::actors::handler::AIMING);
            assert_eq!(r.u32(order + REQUEST + 4), links + 8);
        });
    }

    #[test]
    fn every_stored_period_takes_exactly_the_expected_draws() {
        let order = 0x10000;
        fixture(order, 48, |r| {
            for raw in 0..=u16::MAX {
                r.set_u16(order + PERIOD, raw);
                let mut draws = 0;
                prepare_period(r, order, || {
                    draws += 1;
                    98765
                });
                let scaled = (5 * u32::from(raw)) as i16;
                assert_eq!(draws, u32::from(scaled >= 0));
                assert_eq!(r.u16(order + PERIOD), scaled.unsigned_abs());
                let expected = if scaled > 0 {
                    98765 % i32::from(scaled)
                } else {
                    -i32::from(scaled)
                };
                assert_eq!(r.u16(order + TIME), expected as u16);
            }
        });
    }
}
