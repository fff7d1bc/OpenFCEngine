//! Each pass enters its owner with the current live list head.
use super::{Host, Message, dispatch, world};
use crate::{
    actors_ffi::fragments,
    effects::{
        bolt,
        ribbon::Trail,
        tick::{Pass, Steps},
    },
    records::Records,
    sprites::owner::Owner,
    weapons::area::pulse,
    weapons_ffi::Services,
};

impl Steps for Host<'_> {
    fn pass(&self, pass: Pass, ticks: u32) {
        let r = self.0;
        match pass {
            Pass::AreaWeapons => pulse::tick(r, &mut Services::<false>, ticks),
            Pass::Links => world(r).update_links(),
            Pass::Strands => world(r).update_strands(ticks),
            Pass::Bolts => bolt::update(r, ticks),
            Pass::Rings(first) => world(r).update_rings(first, ticks),
            Pass::Clouds(first) => world(r).update_clouds(first, ticks),
            Pass::Sprites(first) => Owner::update(r, first, ticks),
            Pass::Fragments(first) => fragments::world(r).update(first, ticks),
            Pass::Sweep(first) => fragments::world(r).remove(first),
            Pass::Glows(first) => crate::effects::particles::update_glows(r, first, ticks),
            Pass::Ribbons(first) => Trail::update(r, first, ticks, self),
            Pass::Proximity => world(r).proximity(),
        }
    }

    fn age(&self, owner: u32, ticks: u32) -> bool {
        world(self.0).age(owner, ticks)
    }

    fn notify(&self, handler: u32, owner: u32, method: u32, argument: u32) {
        let message = Message {
            owner,
            method,
            argument,
            extra: 0,
            overrides: core::ptr::null(),
        };
        // SAFETY: the callback consumes scalar keys and a live owner.
        unsafe {
            dispatch(self.0, handler, message);
        }
    }
}

pub(crate) fn advance(r: Records<'_>, ticks: u32) {
    if let Err(kind) = world(r).tick(ticks) {
        crate::world::invalid_effect(kind);
    }
}
