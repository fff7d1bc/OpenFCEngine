//! All three projectile handlers share the same synchronous actor envelope.
//! Typed construction has already initialized their private data, so no
//! projectile request pointer ever crosses the host boundary.
use super::{Actor, Call, Host, Records, SCHEDULER, damage, enter, retire};
use crate::actors::fields;
#[cfg(feature = "module-tests")]
use crate::module_tests::projectile as probes;
use crate::playback::{self, Playback};
use crate::{
    actors::{handler, messages::Method},
    contacts,
    damage::area::Blast,
    geometry::Vec3,
    random,
    targeting::{self, Cone, search},
    terrain_ffi,
    weapons::{
        launch::Projectile,
        projectile::{self, Explosions, Guidance, Motion},
    },
    weapons_ffi::{fc_request_effect, impact, requests},
};
use core::ptr;

impl Motion for Host {
    fn draw(&self) -> u32 {
        random::primary()
    }
    fn floor(&self, r: Records<'_>, point: Vec3) -> i32 {
        terrain_ffi::query(r, point, false, false, false).map_or(0, |sample| sample.height)
    }
    fn blocked(&self, r: Records<'_>, from: Vec3, to: Vec3, floors: bool) -> bool {
        terrain_ffi::surface(r, from, to, floors) != 0
    }
    fn trace(&self, r: Records<'_>, from: Vec3, to: Vec3) -> Option<(u32, Vec3)> {
        let mut point = [0; 3];
        let code = terrain_ffi::ray(r, from, to, false, Some(&mut point));
        (code != 0).then_some((code, point))
    }
    fn field_height(&self, r: Records<'_>, position: u32) -> i32 {
        #[cfg(feature = "module-tests")]
        if let Some(height) = probes::hooks().height {
            return height(position) as i32;
        }
        crate::terrain::flight::height(r, position) as i32
    }
    fn wreckage(&self, value: i32) {
        crate::actors::wreckage::CURRENT.motion(value as u32)
    }
    fn effect(&self, actor: Actor, code: u8) {
        // SAFETY: the actor owns its live instance. There is no placement override.
        unsafe {
            fc_request_effect(actor.key(), code.into(), ptr::null(), 1, 0);
        }
    }
    fn trigger(&self, r: Records<'_>, mine: Actor) {
        super::actor_effects::start(r, mine);
    }
    fn allocate(&self, r: Records<'_>, bytes: u32) -> Option<Actor> {
        #[cfg(feature = "module-tests")]
        if let Some(allocate) = probes::hooks().allocate {
            return Actor::at(allocate(bytes));
        }
        Some(SCHEDULER.allocate(r, self, bytes))
    }
    fn retire(&self, r: Records<'_>, actor: Actor) {
        #[cfg(feature = "module-tests")]
        if let Some(retire) = probes::hooks().retire {
            return retire(actor.key());
        }
        retire(r, actor);
    }
}

impl Guidance for Host {
    fn impact(&self, r: Records<'_>, actor: Actor, selector: u8, mask: u16) {
        #[cfg(feature = "module-tests")]
        if let Some(impact) = probes::hooks().impact {
            return impact(selector, actor.key(), ptr::null(), mask, 2);
        }
        // SAFETY: no placement override, the actor remains in the world
        // throughout the nested effect requests.
        unsafe { impact::emit(r, actor, selector, ptr::null(), mask, 2) }
    }
    fn find(&self, r: Records<'_>, source: Actor, query: search::Query) -> Option<Actor> {
        #[cfg(feature = "module-tests")]
        if let Some(find) = probes::hooks().find {
            return Actor::at(find(source.key(), query));
        }
        search::find(r, source, query, random::primary, |from, to| {
            self.blocked(r, from, to, false)
        })
    }
    fn nearest(
        &self,
        r: Records<'_>,
        source: Actor,
        exclude: Option<Actor>,
        range: u32,
        cutoff: u32,
    ) -> Option<Actor> {
        #[cfg(feature = "module-tests")]
        if let Some(nearest) = probes::hooks().nearest {
            return Actor::at(nearest(
                source.key(),
                exclude.map_or(0, Actor::key),
                range,
                cutoff,
            ));
        }
        targeting::nearest(r, source, exclude, Cone::new(range, cutoff))
    }
    fn launch(&self, r: Records<'_>, shot: Projectile) -> Option<Actor> {
        #[cfg(feature = "module-tests")]
        if let Some(launch) = probes::hooks().launch {
            return probes::companion(launch, shot);
        }
        Actor::at(requests::submit(r, shot))
    }
    fn animate(&self, r: Records<'_>, shot: Actor, state: u32, amount: u32) {
        Playback(state).step(r, Some(shot), amount, 0);
    }
    fn bounds(&self, r: Records<'_>, shot: Actor, frame: i32) {
        playback::bounds(r, shot.shape().key(), frame as u32)
    }
}

impl Explosions for Host {
    fn blast(&self, r: Records<'_>, origin: Actor, blast: Blast) {
        #[cfg(feature = "module-tests")]
        if let Some(area) = probes::hooks().area {
            return area(
                origin.key(),
                blast.power,
                blast.radius as u32,
                blast.source.map_or(0, Actor::key),
            );
        }
        damage::send(r, blast, || {
            contacts::vector(r, origin.key() + fields::POSITION)
        });
    }
    fn direct(&self, r: Records<'_>, shell: Actor, target: Actor, extra: u32) {
        let deliver = |method| {
            Call::new(method, target.key(), shell.key(), extra).dispatch(target.handler(r))
        };
        if deliver(10) != 0 {
            deliver(11);
        }
    }
}

pub(super) fn handle(r: Records<'_>, handler: u32, message: Call) -> u32 {
    let actor = || Actor::at(message.actor).expect("projectile actor");
    let other = || Actor::at(message.argument).expect("projectile contact");
    match message.kind() {
        Method::Size => return projectile::size(handler),
        Method::Init | Method::Release => {}
        Method::Tick => projectile::tick(r, &Host, handler, actor(), message.argument),
        Method::Query => return projectile::accepts(r, handler, actor(), other()).into(),
        Method::Contact => projectile::contact(r, handler, actor(), other()),
        Method::Packet => {
            let Some(packet) = message.packet() else {
                return 0;
            };
            if projectile::packet_allowed(r, actor(), packet) {
                message.common(r);
            }
        }
        Method::Death => {
            projectile::detonate(r, &Host, handler, actor(), message.extra);
            let result = message.common(r);
            if handler != handler::MINE {
                return result;
            }
        }
        _ => return message.common(r),
    }
    0
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_projectile_method(handler: u32, message: Call) -> u32 {
    // SAFETY: the actor catalog supplies the handler and the matching
    // synchronous payload. The size query needs no actor.
    unsafe { enter(|r| handle(r, handler, message)) }
}

#[cfg(feature = "module-tests")]
pub(crate) fn test_split(key: u32, extra: u32) {
    let actor = Actor::at(key).expect("shell");
    // SAFETY: this fixture owns its actor and the optional tagged target.
    unsafe { enter(|r| projectile::detonate(r, &Host, handler::SPLIT, actor, extra)) }
}
