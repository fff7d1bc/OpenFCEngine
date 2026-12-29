//! Live encounter services. The session observer runs before the script.
use super::{Host, retire};
use crate::{actors::Actor, pool_ffi, random, records::Records, regions};

impl regions::Encounters for Host {
    fn draw(&self) -> u32 {
        random::primary()
    }
    fn contact(&self, r: Records<'_>, region: u32, actor: Actor) -> bool {
        crate::observation_ffi::events::encounter(r, region, actor);
        regions::contact(
            r,
            region,
            actor,
            |script, number| {
                crate::scripts_ffi::run(r, script, 0, number, 0);
            },
            |actor| retire(r, actor),
        )
    }
    fn release(&self, region: u32) {
        pool_ffi::release(region)
    }
}
