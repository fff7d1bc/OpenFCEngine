//! Cact records are consumed immediately. They either install persistent
//! data or supply a borrowed setup for synchronous actor construction.

use super::{actors, definitions::ActorResource, setup};
use crate::{
    actors::{Actor, factory::Setup},
    records::Records,
};

pub(crate) const FLIGHT_FIELD_PENDING: u32 = 0x4a2910;

#[derive(Debug, PartialEq, Eq)]
pub enum Rejection {
    Field,
    Chunks,
    References,
    Prop,
    Data,
}

pub trait Admission {
    fn build_field(&self, r: Records<'_>) -> bool;
    fn install(&self, r: Records<'_>, class: u32, actor: &ActorResource) -> bool;
    fn create(&self, r: Records<'_>, setup: &Setup) -> Actor;
}

pub fn admit(r: Records<'_>, item: u32, host: &impl Admission) -> Result<(), Rejection> {
    // The first actor starts terrain preparation even if its own record
    // turns out to be invalid. Only the low byte of this word is a flag.
    if r.u8(FLIGHT_FIELD_PENDING) != 0 {
        r.set_u8(FLIGHT_FIELD_PENDING, 0);
        if !host.build_field(r) {
            return Err(Rejection::Field);
        }
    }
    let actor = ActorResource::read(r, item).ok_or(Rejection::Chunks)?;
    let class = u32::from(r.u8(actor.definition + 4));
    if (setup::FIRST..=setup::LAST).contains(&class) {
        return if host.install(r, class, &actor) {
            Ok(())
        } else if class == 96 {
            Err(Rejection::Prop)
        } else {
            Err(Rejection::Data)
        };
    }
    if actor.references == 0 {
        return Err(Rejection::References);
    }

    let references = actor.resolve(r);
    #[cfg(all(feature = "module-tests", not(test)))]
    crate::module_tests::setup::resolved(actor.definition, references);
    let request = Setup {
        handler: actors::lookup(u32::from(r.u8(actor.definition + 4))),
        references,
        definition: actor.definition,
        hooks: item,
    };
    r.set_u32(item, references);
    r.set_u32(item + 8, 0);
    // Initializers can append children first and can change the parent's
    // live ID. Publish that final ID while the item is still owned.
    let instance = host.create(r, &request);
    r.set_u32(item + 4, instance.id(r));
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{actors::handler, records::fixture};

    struct Host;
    impl Admission for Host {
        fn build_field(&self, r: Records<'_>) -> bool {
            assert_eq!(r.u32(FLIGHT_FIELD_PENDING), 0x12345600);
            true
        }
        fn install(&self, _: Records<'_>, _: u32, _: &ActorResource) -> bool {
            unreachable!()
        }
        fn create(&self, r: Records<'_>, setup: &Setup) -> Actor {
            assert_eq!(setup.handler, handler::PLAYER);
            assert_eq!(r.u32(setup.hooks), setup.references);
            assert_eq!(r.u32(setup.hooks + 8), 0);
            let key = setup.hooks + 512;
            r.set_u32(key + 8, 0x80000007);
            Actor::at(key).unwrap()
        }
    }

    #[test]
    fn missing_and_empty_reference_tables_differ() {
        let item = 0x4a0000;
        let base = item + 48;
        fixture(item, 65536, |r| {
            r.set_u32(FLIGHT_FIELD_PENDING, 0x12345601);
            r.set_u32(item, base);
            r.set_u32(item + 8, u32::MAX);
            r.set_u32(item + 32, 13);
            r.set_u32(base, u32::from_be_bytes(*b"tACT"));
            r.set_u32(base + 4, 13);
            r.set_u8(base + 12, 1);
            assert_eq!(admit(r, item, &Host), Err(Rejection::References));
            assert_eq!(r.u32(item), base);
            r.set_u32(item + 32, 25);
            r.set_u32(base + 13, u32::from_be_bytes(*b"aRSL"));
            r.set_u32(base + 17, 12);
            admit(r, item, &Host).unwrap();
            assert_eq!(r.u32(item + 4), 0x80000007);
        });
    }
}
