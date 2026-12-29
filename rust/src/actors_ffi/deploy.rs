//! Deployment shares the patrol weapon services. Only initialization,
//! sound and the method response differ at the host boundary.
use super::{Actor, Call, armed::Gun, enter};
use crate::{
    actors::{
        aiming::CLOCK,
        deploy::{self, Deployment, Events},
        messages::Method,
    },
    geometry::Vec3,
    playback::{Playback, Start},
    terrain_ffi,
};

impl Events for Gun<'_> {
    fn ranked(&self, point: Vec3, rank: i32) -> i32 {
        terrain_ffi::ranked(self.r, point, rank)
    }
    fn initialize(&self, header: u32) {
        Playback(self.actor.key() + CLOCK).initialize(self.r, header, Start::Forward, 0);
    }
    fn silence(&self, voice: i8) {
        crate::sound::stop(voice.into());
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_deployable_actor_method(call: Call) -> u32 {
    // SAFETY: the actor remains live through delivery and its synchronous callbacks.
    unsafe {
        enter(|r| {
            let owner = || {
                let actor = Actor::at(call.actor).expect("deployable actor");
                Deployment {
                    r,
                    actor,
                    host: Gun { r, actor },
                }
            };
            match call.kind() {
                Method::Size => return deploy::BYTES,
                Method::Init => {
                    call.common(r);
                    owner().initialize(call.definition(r));
                }
                Method::Tick => owner().tick(call.argument),
                Method::Draw => {
                    return super::drawing::model(r, call.actor, owner().groups()).into();
                }
                Method::Color => return owner().groups().into(),
                Method::Death if owner().stop() => {}
                _ => return call.common(r),
            }
            0
        })
    }
}
