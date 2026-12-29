//! The actor method owns its payload through the entire synchronous
//! handoff. Terrain and audio use only record values and scalar keys.
use super::{Call, Host};
use crate::{
    actors::{
        Actor,
        messages::Method,
        platforms::{Services, Surface},
    },
    geometry::Vec3,
    records::{Records, enter},
    terrain_ffi,
};

impl Services for Host {
    fn height(&self, r: Records<'_>, point: Vec3) -> i32 {
        terrain_ffi::query(r, point, false, false, false).map_or(0, |sample| sample.height)
    }
    fn ranked(&self, r: Records<'_>, point: Vec3, rank: i32) -> i32 {
        terrain_ffi::ranked(r, point, rank)
    }
    fn stop(&self, voice: i8) {
        crate::sound::stop(voice.into());
    }
    fn sound(&self, code: u8, x: i32, z: i32) {
        crate::sound::point(code.into(), x as u32, z as u32);
    }
}

pub(super) fn handle(r: Records<'_>, message: Call, surface: Surface) -> u32 {
    let actor = || Actor::at(message.actor).expect("platform actor");
    match message.kind() {
        Method::Size => return surface.size(),
        Method::Init => {
            message.common(r);
            surface.initialize(r, &Host, actor(), message.definition(r));
        }
        Method::Tick => surface.tick(r, &Host, actor(), message.argument),
        Method::Release => {
            surface.release(r, actor());
            let result = message.common(r);
            if surface == Surface::Moving {
                return result;
            }
        }
        Method::Contact if surface != Surface::Moving => {
            surface.contact(r, actor());
            message.common(r);
        }
        _ => return message.common(r),
    }
    0
}

// SAFETY: the actor dispatcher keeps each setup alive until return.
// A size query can run before the actor has been allocated.
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_moving_platform_method(message: Call) -> u32 {
    unsafe { enter(|r| handle(r, message, Surface::Moving)) }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_moving_support_method(message: Call) -> u32 {
    unsafe { enter(|r| handle(r, message, Surface::Lift)) }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_fixed_support_method(message: Call) -> u32 {
    unsafe { enter(|r| handle(r, message, Surface::Fixed)) }
}

// SAFETY: standalone platform checks pass keys of resident supports.
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_register_support(key: u32, material: u8) {
    unsafe {
        enter(|r| crate::terrain::register_support(r, Actor::at(key).expect("support"), material))
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_unregister_support(key: u32) {
    unsafe { enter(|r| crate::terrain::unregister_support(r, Actor::at(key).expect("support"))) }
}
