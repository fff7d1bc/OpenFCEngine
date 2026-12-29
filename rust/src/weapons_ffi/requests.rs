//! The scheduler constructs projectiles from an owned description. The
//! host only needs the common seed during descriptor initialization.
use super::{Actor, Launch, Payload, Records, Vec3};
use crate::playback::{Playback, Start};
use crate::{
    actors::{factory::Seed, storage::Construction},
    actors_ffi, random,
    weapons::{
        launch::{self, Events, Projectile, Setup},
        projectile,
    },
};
#[cfg(feature = "module-tests")]
use core::ptr;

struct Pending<'a> {
    records: Records<'a>,
    projectile: Projectile,
    handler: u32,
    seed: Seed,
    host: Host,
}

impl Construction for Pending<'_> {
    fn handler(&self, _: Records<'_>) -> u32 {
        self.handler
    }
    fn size(&self, handler: u32) -> u32 {
        projectile::size(handler)
    }
    fn initialize(&self, _: u32, actor: Actor) {
        actors_ffi::factory::local(self.records, actor, self.seed);
        launch::initialize(self.records, &self.host, actor, self.projectile);
    }
}

fn create(r: Records<'_>, p: Projectile, host: Host) -> u32 {
    let (handler, seed) = p.actor_seed();
    #[cfg(feature = "module-tests")]
    if let Some(capture) = observers::hooks().capture {
        let request = actors_ffi::factory::Request::projectile(handler, seed);
        return capture(ptr::from_ref(&request).cast());
    }
    actors_ffi::construct(
        r,
        &Pending {
            records: r,
            projectile: p,
            handler,
            seed,
            host,
        },
    )
}

pub(crate) struct Host {
    #[cfg(feature = "module-tests")]
    direction: *const Vec3,
}
pub(crate) const LIVE: Host = Host {
    #[cfg(feature = "module-tests")]
    direction: ptr::null(),
};

impl Events for Host {
    fn draw(&self) -> u32 {
        #[cfg(feature = "module-tests")]
        if let Some(draw) = observers::hooks().draw {
            return draw();
        }
        random::primary()
    }
    fn select_camera(&self, r: Records<'_>, slot: u32) {
        crate::camera::View::select(r, slot);
    }
}

impl Setup for Host {
    fn clip(&self, r: Records<'_>, clips: u32, state: u32) {
        Playback(state).initialize(r, clips, Start::Forward, 0);
    }
    #[cfg(feature = "module-tests")]
    fn direction(&self, provided: Vec3) -> Vec3 {
        if self.direction.is_null() {
            return provided;
        }
        // SAFETY: fc_test_launch_shot keeps these three words live throughout
        // synchronous construction. The draw may have replaced their values.
        unsafe { self.direction.read_unaligned() }
    }
}

pub(super) fn launch(r: Records<'_>, params: &mut Launch, payload: Payload) -> u32 {
    let projectile = launch::prepare(r, &LIVE, params, payload);
    submit(r, projectile)
}

pub(crate) fn submit(r: Records<'_>, projectile: Projectile) -> u32 {
    create(r, projectile, LIVE)
}

#[cfg(feature = "module-tests")]
pub(crate) fn submit_borrowed(
    r: Records<'_>,
    projectile: Projectile,
    direction: *const Vec3,
) -> u32 {
    create(r, projectile, Host { direction })
}

pub(crate) fn debris(r: Records<'_>, model: u32, center: Vec3, actor: Actor) -> u32 {
    #[cfg(feature = "module-tests")]
    if let Some(observe) = observers::hooks().debris {
        observe(model, &center, actor.key());
    }
    let projectile = launch::debris(r, &LIVE, model, center, actor);
    submit(r, projectile)
}

#[cfg(feature = "module-tests")]
use crate::module_tests::launch as observers;
