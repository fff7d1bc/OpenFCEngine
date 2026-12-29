//! Cact data classes install shared definitions or place mission scenery.
//! Csfx batches can select a temporary effect bank and use the same effect
//! loaders. Neither path retains the source item after registration.

use super::{chunks::Chunks, definitions::ActorResource};
use crate::{
    records::Records,
    regions::{Placement, fc_load_mission_region},
    weapons::config::{fc_load_actor_fire_config, fc_load_player_weapon},
};

pub trait Services: Placement {
    fn effect(&self, r: Records<'_>, definition: u32, bytes: u32, bank: u32) -> bool;
    fn aggregate(&self, r: Records<'_>, definition: u32) -> bool;
    fn find(&self, r: Records<'_>, tag: u32, id: u32) -> u32;
    fn prop(&self, r: Records<'_>, definition: u32, model: u32);
    fn sprite(&self, r: Records<'_>, definition: u32);
}

pub const FIRST: u32 = 87;
pub const LAST: u32 = 99;
const BANK: u32 = 86;
const CLOUD: u32 = 94;
const BANKS: u32 = 2;

pub fn dispatch(r: Records<'_>, class: u32, actor: &ActorResource, host: &impl Services) -> bool {
    let find = |tag, id| host.find(r, tag, id);
    match class {
        87 | 89 | 93 => fc_load_visual_effect(r, actor, host),
        88 | 90 => fc_load_strand_or_pieces_effect(r, actor, host),
        91 => fc_load_effect_aggregate(r, actor, host),
        92 => fc_load_ring_effect(r, actor, host),
        94 => fc_load_cloud_effect(r, actor, host),
        95 => fc_load_mission_region(r, actor, host),
        96 => fc_load_mission_prop(r, actor, host),
        97 => fc_load_permanent_sprite(r, actor, host),
        98 => fc_load_actor_fire_config(r, actor, find),
        99 => fc_load_player_weapon(r, actor, find),
        _ => false,
    }
}

fn fc_load_visual_effect(r: Records<'_>, actor: &ActorResource, host: &impl Services) -> bool {
    actor.bytes >= 88 && host.effect(r, actor.definition, 88, actor.bank)
}

fn fc_load_strand_or_pieces_effect(
    r: Records<'_>,
    actor: &ActorResource,
    host: &impl Services,
) -> bool {
    actor.bytes >= 76 && host.effect(r, actor.definition, 76, actor.bank)
}

fn fc_load_effect_aggregate(r: Records<'_>, actor: &ActorResource, host: &impl Services) -> bool {
    actor.bytes >= 48 && host.aggregate(r, actor.definition)
}

fn fc_load_ring_effect(r: Records<'_>, actor: &ActorResource, host: &impl Services) -> bool {
    actor.bytes >= 84 && host.effect(r, actor.definition, 84, actor.bank)
}

fn fc_load_cloud_effect(r: Records<'_>, actor: &ActorResource, host: &impl Services) -> bool {
    actor.bytes >= 96 && host.effect(r, actor.definition, 96, actor.bank)
}

fn fc_load_mission_prop(r: Records<'_>, actor: &ActorResource, host: &impl Services) -> bool {
    if actor.bytes < 36 || actor.count == 0 {
        return false;
    }
    let table = actor.references;
    let item = host.find(r, r.u32(table + 4), r.u32(table + 8));
    if item == 0 || r.u32(item) == 0 {
        return false;
    }
    // Props use the first model even when its authored key is zero.
    r.set_u32(table, actor.count);
    r.set_u32(table + 8, item);
    host.prop(r, actor.definition, r.u32(item));
    true
}

fn fc_load_permanent_sprite(r: Records<'_>, actor: &ActorResource, host: &impl Services) -> bool {
    // All sprites need RGB through byte 37. An animated type also
    // reads the signed interval at bytes 40 and 41.
    if actor.bytes < 38 || ((r.u8(actor.definition + 21) as i8) < 0 && actor.bytes < 42) {
        return false;
    }
    host.sprite(r, actor.definition);
    true
}

pub fn effects(r: Records<'_>, item: u32, host: &impl Services) -> Option<()> {
    if r.u32(item + 32) == 0 {
        return None;
    }
    let mut chunks = Chunks::new(r, r.u32(item), r.u32(item + 32)).ok()?;
    let mut actor = ActorResource {
        item,
        ..ActorResource::default()
    };
    while let Some(chunk) = chunks.next().ok()? {
        if chunk.span < 13 {
            return None;
        }
        actor.definition = chunk.key + 8;
        actor.bytes = chunk.span - 8;
        let class = u32::from(r.u8(actor.definition + 4));
        if class == BANK {
            if actor.bytes < 24 {
                return None;
            }
            actor.bank = r.u32(actor.definition + 20);
            if actor.bank >= BANKS {
                return None;
            }
        } else if !(FIRST..=CLOUD).contains(&class) || !dispatch(r, class, &actor, host) {
            return None;
        }
    }
    Some(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{geometry::Vec3, records::fixture};
    use core::cell::Cell;

    struct Observe(Cell<u32>);
    impl Placement for Observe {
        fn allocate(&self, _: u32) -> u32 {
            unreachable!()
        }
        fn ranked(&self, _: Records<'_>, _: Vec3, _: i32) -> i32 {
            unreachable!()
        }
        fn draw(&self) -> u32 {
            unreachable!()
        }
    }
    impl Services for Observe {
        fn effect(&self, _: Records<'_>, _: u32, bytes: u32, bank: u32) -> bool {
            assert_eq!(bytes, 88);
            self.0.set(bank);
            true
        }
        fn aggregate(&self, _: Records<'_>, _: u32) -> bool {
            unreachable!()
        }
        fn find(&self, _: Records<'_>, _: u32, _: u32) -> u32 {
            unreachable!()
        }
        fn prop(&self, _: Records<'_>, _: u32, _: u32) {
            unreachable!()
        }
        fn sprite(&self, _: Records<'_>, _: u32) {
            unreachable!()
        }
    }

    #[test]
    fn bank_is_scoped_to_one_batch_and_data_classes_are_rejected() {
        let item = 0x10000;
        let bank = item + 48;
        let effect = bank + 32;
        fixture(item, 512, |r| {
            let host = Observe(Cell::new(0));
            r.set_u32(item, bank);
            r.set_u32(item + 32, 128);
            r.set_u32(bank + 4, 32);
            r.set_u8(bank + 12, 86);
            r.set_u32(bank + 28, 1);
            r.set_u32(effect + 4, 96);
            r.set_u8(effect + 12, 93);
            effects(r, item, &host).unwrap();
            assert_eq!(host.0.get(), 1);
            r.set_u32(bank + 28, 2);
            assert!(effects(r, item, &host).is_none());
            r.set_u32(item, effect);
            r.set_u32(item + 32, 96);
            effects(r, item, &host).unwrap();
            assert_eq!(host.0.get(), 0);
            r.set_u8(effect + 12, 95);
            assert!(effects(r, item, &host).is_none());
        });
    }
}
