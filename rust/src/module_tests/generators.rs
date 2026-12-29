//! Linked callers can isolate one generator and intercept nested messages.
use crate::{
    effects::particles::update_glows,
    effects_ffi::{
        Message,
        dispatch::{Target, route},
        world,
    },
    records::{Records, enter},
};
pub(crate) unsafe fn dispatch(_: Records<'_>, handler: u32, message: Message) -> u32 {
    // SAFETY: the linked caller can observe and replace nested calls.
    unsafe { fc_effect_dispatch(handler, message) }
}
unsafe extern "C" {
    fn fc_effect_dispatch(handler: u32, message: Message) -> u32;
    fn fc_check_effect_target(target: u32, message: Message) -> u32;
}

#[unsafe(no_mangle)]
extern "C" fn fc_check_effect_dispatch(handler: u32, message: Message) -> u32 {
    route(handler, message, |target, message| {
        // SAFETY: the caller records the scalar fields and the opaque
        // pointer without following it. Probe numbers follow Target.
        unsafe { fc_check_effect_target(target as u32, message) }
    })
}

// Give each fixture only the selected entry. Nested callbacks still
// go to that fixture's dispatcher instead of linking every subsystem.
macro_rules! entry {
    ($name:ident,$target:ident) => {
        #[unsafe(no_mangle)]
        unsafe extern "C" fn $name(message: Message) -> u32 {
            // SAFETY: the fixture supplies a live owner and placement.
            unsafe { enter(|r| Target::$target.deliver(r, message)) }
        }
    };
}
entry!(fc_ring_effect, Ring);
entry!(fc_cloud_effect, Cloud);
entry!(fc_sprite_effect, Sprite);
entry!(fc_fragment_effect, Fragment);
entry!(fc_glow_effect, Glow);
entry!(fc_strand_effect, Strand);
entry!(fc_ribbon_effect, Ribbon);
entry!(fc_point_attachment, Point);
entry!(fc_chain_attachment, Chain);

#[unsafe(no_mangle)]
extern "C" fn fc_create_cloud(def: u32) -> u32 {
    // SAFETY: the fixture supplies a complete emitter definition.
    unsafe { enter(|r| world(r).create_cloud(def)) }
}
#[unsafe(no_mangle)]
extern "C" fn fc_create_glow(def: u32) -> u32 {
    // SAFETY: the fixture supplies a complete glow definition.
    unsafe { enter(|r| world(r).create_glow(def)) }
}
#[unsafe(no_mangle)]
extern "C" fn fc_tick_clouds(first: u32, ticks: u32) {
    // SAFETY: the fixture owns the active list.
    unsafe { enter(|r| world(r).update_clouds(first, ticks)) }
}
#[unsafe(no_mangle)]
extern "C" fn fc_tick_glows(first: u32, ticks: u32) {
    // SAFETY: the fixture owns the active list.
    unsafe { enter(|r| update_glows(r, first, ticks)) }
}
