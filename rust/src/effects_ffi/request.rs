//! Only a synchronous effect call can see its placement. A queued
//! request retains an actor identity instead of the borrowed pointer.
use super::{Host, Message, dispatch, enter, world};
use crate::{
    actors::Actor,
    actors_ffi,
    effects::{
        request::{Events, Origin, Overrides},
        ribbon::Trail,
    },
    geometry::Vec3,
    records::Records,
    sprites::owner::Owner,
    sprites_ffi,
};
use core::ffi::c_void;

#[derive(Clone, Copy, Default)]
pub(crate) struct Data(*const u8);

impl Overrides for Data {
    fn byte(self, offset: usize) -> Option<u8> {
        // SAFETY: callers provide the optional 76-byte placement through
        // the current request. Some caller records have byte alignment.
        (!self.0.is_null()).then(|| unsafe { self.0.add(offset).read() })
    }
}

impl Events for Host<'_> {
    type Data = Data;

    fn groups(&self, actor: Actor) -> u8 {
        actors_ffi::drawing::groups(self.0, actor)
    }
    fn sprite(&self, def: u32) -> u32 {
        Owner::create(self.0, def, &sprites_ffi::Host)
    }
    fn ribbon(&self, def: u32) -> u32 {
        Trail::create(self.0, def, self)
    }
    fn cloud(&self, def: u32) -> u32 {
        world(self.0).create_cloud(def)
    }
    fn glow(&self, def: u32) -> u32 {
        world(self.0).create_glow(def)
    }
    fn dispatch(&self, owner: u32, method: u32, data: Data) -> u32 {
        let handler = self.0.u32(owner + super::effects::METHOD);
        let message = Message {
            owner,
            method,
            argument: 0,
            extra: 0,
            overrides: data.0.cast(),
        };
        // SAFETY: both the owner and any borrowed placement are live.
        unsafe { dispatch(self.0, handler, message) }
    }
    fn shake(&self, actor: Actor, power: u32) {
        #[cfg(not(feature = "module-tests"))]
        crate::camera::shake(self.0, actor, power as i32);
        #[cfg(feature = "module-tests")]
        crate::module_tests::effects::shake(actor, power);
    }
    fn damage(&self, origin: Origin, power: u16, radius: i16, source: u32) {
        #[cfg(not(feature = "module-tests"))]
        {
            use crate::damage::area::{Blast, Pattern};
            let blast = Blast {
                power: power.into(),
                radius: radius.into(),
                source: Actor::at(source),
                pattern: Pattern::Circle,
            };
            actors_ffi::damage::send(self.0, blast, || origin.sample(self.0));
        }
        #[cfg(feature = "module-tests")]
        crate::module_tests::effects::damage(self.0, origin, power, radius, source);
    }
    fn sound_event(&self, cue: u8, actor: u32) {
        crate::sound::event(cue.into(), actor)
    }
    fn sound_point(&self, cue: u8, point: Vec3) {
        crate::sound::point(cue.into(), point[0] as u32, point[2] as u32)
    }
}

pub(crate) fn center(r: Records<'_>, player: u32) -> Vec3 {
    #[cfg(not(feature = "module-tests"))]
    {
        crate::effects::request::center(r, player)
    }
    #[cfg(feature = "module-tests")]
    {
        crate::module_tests::effects::center(r, player)
    }
}

#[cfg(not(feature = "module-tests"))]
pub(crate) unsafe fn fc_attach_effect(
    owner: u32,
    code: u32,
    bank: u32,
    data: *const c_void,
    handler: u32,
    force: i32,
) -> u32 {
    // SAFETY: the caller keeps the optional placement live until return.
    unsafe {
        enter(|r| {
            world(r).attach(
                owner,
                code as u8,
                bank,
                Data(data.cast()),
                handler,
                force as u8 != 0,
            )
        })
    }
}

#[cfg(not(feature = "module-tests"))]
pub(crate) unsafe fn fc_spawn_effect(
    link: u32,
    parent: u32,
    code: u32,
    data: *const c_void,
    bank: u32,
) -> u32 {
    // SAFETY: the link, parent and optional placement belong to this pass.
    unsafe { enter(|r| world(r).spawn(link, parent, code as u8, Data(data.cast()), bank)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_check_request_effect(
    owner: u32,
    code: u32,
    data: *const c_void,
    bank: u32,
    handler: u32,
) -> u32 {
    // SAFETY: the fixture supplies the same placement as a live request.
    unsafe { fc_request_effect(owner, code, data, bank, handler) }
}

pub(crate) unsafe fn fc_request_effect(
    owner: u32,
    code: u32,
    data: *const c_void,
    bank: u32,
    handler: u32,
) -> u32 {
    // SAFETY: only the live request and its initial generator borrow data.
    unsafe { enter(|r| world(r).request(owner, code as u8, Data(data.cast()), bank, handler)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_flash_range(point: *const Vec3) {
    // SAFETY: the fixture supplies three consecutive words.
    unsafe { enter(|r| crate::effects::request::flash(r, Origin::Local(point.read_unaligned()))) }
}
