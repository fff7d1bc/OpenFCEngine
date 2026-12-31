//! Expose strand and allocation services to the live area weapon pass.
#[cfg(feature = "module-tests")]
use super::enter;
use super::{Actor, Services, loadout};
use crate::effects::RecordPool;
use crate::effects_ffi::{Message, dispatch};
use crate::random;
use crate::weapons::beam::{self, Style};
use crate::{
    geometry::Vec3,
    weapons::area::{
        Effects, Impact,
        pulse::{self, Strand},
    },
};

unsafe extern "C" {}

impl Effects for Services<false> {
    fn impact(&mut self, r: Records<'_>, handler: u32, target: Actor, impact: Impact) {
        crate::actors_ffi::send_impact(r, handler, target, impact)
    }
}

impl pulse::Host for Services<false> {
    fn draw(&mut self) -> u32 {
        random::primary()
    }
    fn release(&mut self, r: Records<'_>, pulse: u32) {
        loadout::release(r, self, pulse);
    }
    fn repeat(&mut self, actor: Actor, event: u32) {
        crate::sound::repeat(actor.key(), event);
    }
    fn fixed(&mut self, r: Records<'_>, point: Vec3, radius: u16) -> u32 {
        beam::Host::fixed(self, r, point, radius)
    }
    fn attached(&mut self, r: Records<'_>, actor: Actor) -> u32 {
        beam::Host::attached(self, r, actor, 24)
    }
    fn strand(&mut self, r: Records<'_>, head: u32, tail: u32, kind: Strand) {
        let style = match kind {
            Strand::Delayed => Style::new(4, [255, 96, 0], 2048, 0, 0),
            Strand::Turn => Style::new(8, [48, 48, 64], 512, 0x3000, 0),
            Strand::Link => Style::LINK,
        };
        beam::Host::strand(self, r, head, tail, style);
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_tick_area_weapons(elapsed: u32) {
    // SAFETY: the effect phase supplies the current mission records.
    unsafe { enter(|r| pulse::tick(r, &mut Services::<false>, elapsed)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_test_sweep_area_weapons() {
    // SAFETY: the loadout fixture supplies live test record pools.
    unsafe { enter(crate::weapons::area::sweep) }
}

use crate::weapons::area::ribbon::{self, Kind};
use crate::{records::Records, terrain_ffi};
use core::ptr;

#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_take_record(pool: u32) -> u32;
}

impl ribbon::Host for Services<false> {
    fn center(&mut self, r: Records<'_>, player: u32) -> Vec3 {
        crate::effects_ffi::request::center(r, player)
    }

    fn take(&mut self, r: Records<'_>, pool: u32) -> u32 {
        #[cfg(not(feature = "module-tests"))]
        {
            RecordPool(pool).take(r)
        }
        #[cfg(feature = "module-tests")]
        {
            let _ = r;
            // SAFETY: the linked fixture supplies a synthetic point node.
            unsafe { fc_take_record(pool) }
        }
    }

    fn request(
        &mut self,
        source: u32,
        code: u8,
        placement: Option<&[u32; 19]>,
        bank: bool,
        handler: u32,
    ) -> u32 {
        let data = placement.map_or(ptr::null(), |p| p.as_ptr().cast());
        // SAFETY: only the request's handler key survives. The placement
        // words are live through synchronous attachment and finalization.
        unsafe { super::fc_request_effect(source, code.into(), data, bank.into(), handler) }
    }

    fn timeout(&mut self, r: Records<'_>, handler: u32, owner: u32) {
        let message = Message {
            method: 8,
            owner,
            argument: 0,
            extra: 0,
            overrides: ptr::null(),
        };
        // SAFETY: the attached generator receives its own final message.
        unsafe {
            dispatch(r, handler, message);
        }
    }

    fn trace(&mut self, r: Records<'_>, from: Vec3, to: Vec3) -> Option<Vec3> {
        terrain_ffi::intersection(r, from, to)
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_shot_point(
    source: u32,
    parent: u32,
    target: u32,
    model: u32,
    socket: u8,
    amount: u32,
) {
    let shot = ribbon::Shot {
        source,
        parent,
        target,
        model,
        socket,
        amount,
    };
    // SAFETY: the firing action supplies live model and weapon keys.
    unsafe { enter(|r| shot.start(r, &mut Services::<false>)) }
}

impl Message {
    pub(crate) fn attachment(self, r: Records<'_>, kind: Kind) -> u32 {
        kind.call(
            r,
            &mut Services::<false>,
            self.owner,
            self.method,
            self.argument,
            self.extra,
        )
    }
}

use crate::{pool::Route, pool_ffi::storage};

impl loadout::Storage for Services<false> {
    fn allocate(&self, bytes: u32) -> u32 {
        storage::allocate(bytes, Route::Low)
    }
    fn release(&self, key: u32) {
        storage::release(key)
    }
    fn dome(&self, r: Records<'_>, size: i16, flags: u8) -> u32 {
        crate::effects_ffi::world(r).create_dome(size, flags)
    }
    #[cfg(not(feature = "module-tests"))]
    fn release_dome(&self, r: Records<'_>, dome: u32) {
        crate::effects_ffi::world(r).release_dome(dome);
    }
    #[cfg(feature = "module-tests")]
    fn release_dome(&self, _: Records<'_>, dome: u32) {
        crate::module_tests::effects::release_dome(dome);
    }
    fn create_pool(&self, r: Records<'_>, key: u32, stride: u32, capacity: u32) {
        RecordPool(key).create(r, stride, capacity, |bytes| {
            storage::allocate(bytes, Route::High)
        });
    }
    fn release_pool(&self, r: Records<'_>, key: u32) {
        RecordPool(key).release(r, storage::release);
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_begin_area_weapons() {
    // SAFETY: the effect phase has initialized both effect banks.
    unsafe { enter(|r| loadout::begin(r, &Services::<false>)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_end_area_weapons() {
    // SAFETY: the renderer still owns all borrowed projection buffers.
    unsafe { enter(|r| loadout::end(r, &Services::<false>)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_test_reserve_pulse(actor: u32, slot: u32) -> u32 {
    // SAFETY: the standalone fixture has set up both record pools.
    unsafe {
        enter(|r| loadout::reserve(r, &Services::<false>, super::owner(actor), slot).unwrap_or(0))
    }
}
