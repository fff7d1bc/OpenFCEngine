//! The caller lends effect placement through the synchronous message.
//! Common methods use only the scalar fields and the live owner record.
pub(crate) mod dispatch;
#[cfg(feature = "module-tests")]
pub(crate) use crate::module_tests::generators::dispatch;
#[cfg(not(feature = "module-tests"))]
pub(crate) use dispatch::dispatch;
pub(crate) mod request;
#[cfg(not(feature = "module-tests"))]
pub(crate) use request::{fc_attach_effect, fc_spawn_effect};
mod ribbon;
mod ring;
mod strand;
#[cfg(not(feature = "module-tests"))]
pub(crate) mod tick;

use crate::{
    actors_ffi::send_impact,
    effects,
    records::{Records, enter},
    weapons::area::Impact,
};
use core::{ffi::c_void, mem};

#[repr(C)]
#[derive(Clone, Copy)]
pub(crate) struct Message {
    pub method: u32,
    pub owner: u32,
    pub argument: u32,
    pub extra: u32,
    pub overrides: *const c_void,
}

const _: () = {
    assert!(mem::size_of::<Message>() == 24 && mem::align_of::<Message>() == 8);
    assert!(mem::offset_of!(Message, overrides) == 16);
};

pub(crate) fn prepare(r: Records<'_>, message: Message) -> u32 {
    effects::prepare(r, message.owner, message.method)
}

pub(crate) fn common(r: Records<'_>, message: Message) -> u32 {
    effects::common(r, message.owner, message.method, |actor, amount| {
        let hit = Impact {
            id: 0,
            source: 0,
            amount,
            kind: 1,
        };
        send_impact(r, actor.handler(r), actor, hit);
    })
}

use crate::{
    actors::Actor,
    effects::{Services, World},
    geometry::Vec3,
    pool_ffi::storage,
    weapons_ffi::fc_request_effect,
};
use core::ptr;

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    pub(crate) fn fc_spawn_effect(
        link: u32,
        parent: u32,
        code: u32,
        data: *const c_void,
        bank: u32,
    ) -> u32;
    #[cfg(feature = "module-tests")]
    pub(crate) fn fc_attach_effect(
        owner: u32,
        code: u32,
        bank: u32,
        data: *const c_void,
        handler: u32,
        force: i32,
    ) -> u32;
    #[cfg(feature = "module-tests")]
    fn trap_remove_sprite(node: u32);
}

pub(crate) struct Host<'a>(Records<'a>);

pub(crate) fn world(r: Records<'_>) -> World<'_, Host<'_>> {
    World { r, host: Host(r) }
}

impl Host<'_> {
    fn placement(&self, key: u32) -> *const c_void {
        if key == 0 {
            ptr::null()
        } else {
            self.0.host_word(key)
        }
    }
}

impl effects::particles::Emitter for Host<'_> {
    fn crowded(&self) -> bool {
        storage::crowded()
    }
}

impl effects::Storage for Host<'_> {
    fn allocate(&self, bytes: u32, route: crate::pool::Route) -> u32 {
        storage::allocate(bytes, route)
    }
    fn free(&self, key: u32) {
        storage::release(key);
    }
    fn floor(&self, point: Vec3) -> i32 {
        crate::terrain_ffi::query(self.0, point, false, false, false)
            .map_or(0, |sample| sample.height)
    }
}

impl Services for Host<'_> {
    fn request(&self, actor: Actor, id: u8, player: bool) {
        // SAFETY: the live actor is the only source of placement.
        unsafe {
            fc_request_effect(actor.key(), id.into(), ptr::null(), player.into(), 0);
        }
    }

    fn take(&self, pool: u32) -> u32 {
        storage::take(pool)
    }

    fn notify(&self, handler: u32, owner: u32, method: u32) -> u32 {
        let message = Message {
            method,
            owner,
            argument: 0,
            extra: 0,
            overrides: ptr::null(),
        };
        // SAFETY: no placement outlives the notification.
        unsafe { dispatch(self.0, handler, message) }
    }

    fn spawn(&self, link: u32, parent: u32, id: u8, placement: u32, bank: u32) -> u32 {
        // SAFETY: the current request owns any placement through this call.
        unsafe { fc_spawn_effect(link, parent, id.into(), self.placement(placement), bank) }
    }

    fn attach(&self, actor: u32, id: u8, bank: u32, placement: u32) -> u32 {
        // SAFETY: the override belongs to the currently live request.
        unsafe { fc_attach_effect(actor, id.into(), bank, self.placement(placement), 0, 1) }
    }

    fn remove_sprite(&self, node: u32) {
        #[cfg(not(feature = "module-tests"))]
        crate::sprites::remove(self.0, node);
        #[cfg(feature = "module-tests")]
        // SAFETY: the isolated fixture owns this synthetic sprite key.
        unsafe {
            trap_remove_sprite(node);
        }
    }

    fn center(&self, player: u32) -> Vec3 {
        request::center(self.0, player)
    }
}

#[cfg(not(feature = "module-tests"))]
pub(crate) mod actors {
    use super::*;
    pub(crate) fn queue(r: Records<'_>, actor: Actor) {
        world(r).queue(actor);
    }
    pub(crate) fn start(r: Records<'_>, actor: Actor) {
        world(r).start(actor);
    }
    pub(crate) fn set(r: Records<'_>, actor: Actor, id: u8, start: bool) {
        world(r).set(actor, id, start);
    }
    pub(crate) fn injury(r: Records<'_>, actor: Actor, channels: u16) {
        world(r).injury(actor, channels);
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_effect_control(id: u8, bank: u32) -> u32 {
    effects::control(bank, id)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_update_effect_links() {
    // SAFETY: the simulation owns all current effect attachments.
    unsafe { enter(|r| world(r).update_links()) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_clear_effect_links() {
    // SAFETY: teardown has released the owners but retains the link pool.
    unsafe { enter(|r| world(r).clear_links()) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_drain_actor_effects() {
    // SAFETY: mission setup owns both definition banks and the request pool.
    unsafe { enter(|r| world(r).drain()) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_age_effect(owner: u32, elapsed: u32) -> i32 {
    // SAFETY: the caller keeps the owner linked until this call returns.
    unsafe { enter(|r| world(r).age(owner, elapsed).into()) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_update_proximity() {
    // SAFETY: the simulation owns all current requests and active buckets.
    unsafe { enter(|r| world(r).proximity()) }
}

#[cfg(feature = "module-tests")]
mod probes {
    use super::*;

    fn visit(actor: u32, f: impl FnOnce(World<'_, Host<'_>>, Actor)) {
        // SAFETY: the caller supplies the mapped actor and fixture records.
        unsafe { enter(|r| f(world(r), Actor::at(actor).expect("fixture actor"))) }
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_check_queue_actor_effect(actor: u32) {
        visit(actor, |w, a| w.queue(a))
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_check_set_actor_effect(actor: u32, id: u8, start: i32) {
        visit(actor, |w, a| w.set(a, id, start != 0))
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_check_publish_injury_effects(actor: u32, channels: u16) {
        visit(actor, |w, a| w.injury(a, channels))
    }
}

impl effects::lifetime::Mission for Host<'_> {
    fn begin_area(&self) {
        crate::weapons::area::pulse::loadout::begin(self.0, &crate::weapons_ffi::Services::<false>);
    }
    fn end_area(&self) {
        crate::weapons::area::pulse::loadout::end(self.0, &crate::weapons_ffi::Services::<false>);
    }
    fn aggregates(&self, count: u32) -> u32 {
        crate::pool_ffi::create(count, 8, crate::pool::Route::High)
    }
    fn release_owner(&self, handler: u32, owner: u32) {
        self.notify(handler, owner, 10);
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_begin_effects() {
    // SAFETY: the isolated mission fixture owns a fresh arena.
    unsafe { enter(|r| world(r).begin()) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_end_effects() {
    // SAFETY: the fixture retains all tables until teardown returns.
    unsafe { enter(|r| world(r).end()) }
}
