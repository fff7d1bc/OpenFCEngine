//! Mission loading, scripts, the renderer and the audio clock each
//! reach the prop grid once per operation through these scalar entries.
use super::Host;
use crate::{actors::props::Services, geometry::Vec3, records::Records, terrain_ffi};
#[cfg(feature = "module-tests")]
use crate::{
    actors::props::{self, Request},
    records::enter,
};

// SAFETY: the live mission owns the prop pool on this thread. Audio takes
// scalar samples. Rendering consumes its attribute word synchronously.
impl Services for Host {
    fn allocate(&self, pool: u32) -> u32 {
        crate::pool_ffi::storage::take(pool)
    }
    fn release(&self, pool: u32, prop: u32) {
        crate::pool_ffi::storage::give_back(pool, prop)
    }
    fn ranked(&self, r: Records<'_>, point: Vec3, rank: i32) -> i32 {
        terrain_ffi::ranked(r, point, rank)
    }
    fn draw(&self, r: Records<'_>, prop: u32) {
        super::draw_model(r, prop, 0);
    }
    fn start_voice(&self, sound: u8, owner: u32, [x, _, z]: Vec3) -> i32 {
        crate::sound::add(sound.into(), owner, x as u32, z as u32)
    }
    fn move_voice(&self, voice: i8, [x, _, z]: Vec3) {
        crate::sound::move_source(voice.into(), x as u32, z as u32);
    }
    fn priority(&self, voice: i8) -> u8 {
        crate::sound::priority(voice.into()) as u8
    }
    fn stop_voice(&self, voice: i8) {
        crate::sound::stop(voice.into());
    }
}

// SAFETY: these four entries run on the simulation thread with the
// mission record directory live. No callback retains a record reference.
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_create_mission_prop(definition: u32, model: u32) -> i32 {
    unsafe {
        enter(|r| props::create(r, &Host, Request::Mission { definition }, model, u32::MAX).into())
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_edit_prop(number: u32, command: u32, value: u32) {
    unsafe { enter(|r| props::edit(r, &Host, number, command, value)) }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_update_props(z: u32, x: u32, fields: u32) {
    unsafe { enter(|r| props::visit(r, &Host, z, x, fields)) }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_update_prop_voices(elapsed: u32) {
    unsafe { enter(|r| props::age_voices(r, &Host, elapsed)) }
}

#[cfg(feature = "module-tests")]
pub(crate) fn fixture_create(r: Records<'_>, request: Request, model: u32, duration: u32) -> bool {
    props::create(r, &Host, request, model, duration)
}
