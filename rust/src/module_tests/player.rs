//! The damage and turn checks supply an existing body and proxy, without
//! allocating a mission, a display or an animation bank.
use crate::actors::Actor;
use crate::lifetime::Spawn;
use crate::mission::State;
use crate::player::setup;
use crate::records::enter;
use crate::{bindings, camera, camera_ffi};

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_bind_player(actor: u32, block: u32, spawn: Spawn) {
    let actor = Actor::at(actor).expect("fixture body");
    // SAFETY: the isolated test owns the full records and the free slot.
    unsafe {
        enter(|r| {
            let p = bindings::publish(r, actor, block, 0).unwrap();
            p.accept_fixture(spawn).unwrap();
        })
    }
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_player_key(side: u32) -> u32 {
    bindings::published().key(side)
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_set_player(side: u32, actor: u32) {
    bindings::published().seed(side, actor);
}

type Observe = extern "C" fn(u32, u32, u32);
static CAMERA: State<Option<Observe>> = State::new(None);
#[unsafe(no_mangle)]
extern "C" fn fc_test_player_setup(callback: Option<Observe>) {
    CAMERA.try_with(|hook| *hook = callback).unwrap();
}
pub fn camera(stage: u32, body: Actor, mode: u8) {
    if let Some(callback) = CAMERA.try_with(|hook| *hook).unwrap() {
        callback(stage, body.key(), mode.into());
    }
}

// SAFETY for the setup examples below: the C caller owns live synthetic
// records, including the complete camera tables, throughout the call.
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_prepare_camera_heights() {
    unsafe { enter(camera::prepare) }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_start_camera(actor: u32, mode: u32) {
    let body = Actor::at(actor).expect("fixture body");
    unsafe { enter(|r| camera::start(r, &mut camera_ffi::Host(r), body, mode)) }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_player_spawn(definition: u32, actor: u32) {
    let body = Actor::at(actor).expect("fixture body");
    unsafe { enter(|r| setup::spawn(r, body, setup::Definition(definition))) }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_apply_spawn_pose(actor: u32, player: u32, heading: i16) {
    let body = Actor::at(actor).expect("fixture body");
    unsafe { enter(|r| setup::pose(r, body, player, heading)) }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_player_requests(actor: u32) {
    let body = Actor::at(actor).expect("fixture body");
    unsafe { enter(|r| setup::requests(r, body)) }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_clear_transients(player: u32) {
    unsafe { enter(|r| crate::movement::drive::clear_transients(r, player)) }
}

const _: () = {
    use core::mem::{align_of, offset_of, size_of};
    assert!(size_of::<Spawn>() == 16 && align_of::<Spawn>() == 4);
    assert!(offset_of!(Spawn, position) == 0 && offset_of!(Spawn, heading) == 12);
};
