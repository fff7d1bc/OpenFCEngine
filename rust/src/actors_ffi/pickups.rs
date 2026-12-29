//! Both pickup classes also remain callable by the C actor catalog.
use super::{Actor, Call, Records, enter, vitals};
use crate::{
    actors::{
        messages::Method,
        pickups::{self, pad},
        wreckage,
    },
    geometry::Vec3,
    terrain_ffi,
    weapons_ffi::fc_request_effect,
};

pub(super) struct Host<'a>(pub(super) Records<'a>);

impl pickups::Events for Host<'_> {
    fn floor(&self, point: Vec3, rank: i32) -> i32 {
        terrain_ffi::ranked(self.0, point, rank)
    }
    fn meter(&self, block: u32, health: i32) {
        vitals::meter(self.0, block, health)
    }
    fn injury(&self, actor: Actor, previous: i32) {
        vitals::injury(self.0, actor, previous)
    }
    fn restore(&self, captain: Actor) {
        crate::flight::Aircraft {
            r: self.0,
            actor: captain,
        }
        .restore(&super::aircraft::Sky(self.0));
    }
    fn retire(&self, item: Actor) {
        super::retire(self.0, item);
    }
    fn script(&self, program: u32, number: u16, pad: Actor) {
        crate::scripts_ffi::run(self.0, program, 0, number.into(), pad.key());
    }
    fn effect(&self, recipient: Actor, proxy: Actor) {
        let mut placement = [0u32; 19];
        placement[17] = proxy.shape().key();
        placement[18] = 64 << 8;
        // SAFETY: effect setup copies the local placement during the call.
        unsafe {
            fc_request_effect(recipient.key(), 200, placement.as_ptr().cast(), 1, 0);
        }
    }
}

pub(super) fn loose(r: Records<'_>, message: Call) -> u32 {
    let item = || Actor::at(message.actor).expect("pickup actor");
    match message.kind() {
        Method::Size => return 216,
        Method::Init => {
            message.common(r);
            pickups::initialize(r, &Host(r), item(), message.definition(r));
        }
        Method::Query => {
            let other = Actor::at(message.argument).expect("pickup entrant");
            return pickups::query(r, &Host(r), item(), other).into();
        }
        Method::Contact => {
            if let Some(other) = Actor::at(message.argument) {
                pickups::collect(r, &Host(r), item(), other);
            }
        }
        Method::Tick => pickups::update(r, item(), message.argument as u16),
        _ => return message.common(r),
    }
    0
}

pub(super) fn supply(r: Records<'_>, message: Call) -> u32 {
    let pad = || Actor::at(message.actor).expect("supply pad");
    match message.kind() {
        Method::Size => return 308,
        Method::Init => {
            message.common(r);
            pad::initialize(r, &Host(r), pad(), message.definition(r), || {
                message.references(r)
            });
        }
        Method::Query => {
            if let Some(other) = Actor::at(message.argument) {
                pad::query(r, pad(), other);
            }
            return 1;
        }
        Method::Tick => pad::update(r, &Host(r), pad(), message.argument, &wreckage::CURRENT),
        Method::Draw if pad::visible(r, pad()) => {
            let pad = pad();
            if pad.flags(r) & 32 == 0 {
                message.common(r);
                return super::draw_model(r, pad.key() + pad::ITEM, pad::attributes(r, pad)) as u32;
            }
        }
        _ => return message.common(r),
    }
    0
}

// SAFETY: the actor catalog supplies the live handler arguments for this call.
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_pickup_method(message: Call) -> u32 {
    unsafe { enter(|r| loose(r, message)) }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_supply_pad_method(message: Call) -> u32 {
    unsafe { enter(|r| supply(r, message)) }
}
