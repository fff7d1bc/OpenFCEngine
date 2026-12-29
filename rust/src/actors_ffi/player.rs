//! A player creation message has the same lifetime as the synchronous
//! factory call. Copy its setup keys before publishing the local pilot.
use super::Call;
use crate::actors::Actor;
use crate::movement::drive::Track;
use crate::playback::{Playback, Start};
use crate::player::setup::{self, Definition, References};
use crate::records::Records;

unsafe extern "C" {
    fn fc_player_fatal(format: *const core::ffi::c_char, ...) -> !;
}

pub fn initialize(r: Records<'_>, call: Call) {
    let actor = Actor::at(call.actor).expect("player body");
    // The actor factory has a live pool and a writable body.
    // The setup pointer, when present, references the four fields of
    // FcActorSetup for the entire call, including actor initialization.
    let block = crate::pool_ffi::storage::allocate(setup::BLOCK_BYTES, crate::pool::Route::Low);
    setup::assign(r, actor, block);
    call.initialize(r);
    let model = r.u32(actor.shape().key());
    Playback(Track::Body(actor).key()).initialize(r, r.u32(model + 16), Start::Forward, 0);
    let definition = call.definition(r);
    let references = call.references(r);
    let preferred = r.u8(definition + 39) as i8;
    if setup::create(
        r,
        actor,
        block,
        preferred,
        Definition(definition),
        References(references),
    )
    .is_err()
    {
        // SAFETY: the argument widths match the host diagnostic.
        unsafe {
            fc_player_fatal(
                c"Cannot publish player %u in slot %d".as_ptr(),
                actor.key(),
                i32::from(preferred),
            )
        }
    }
}

// SAFETY for setup services: the game thread owns all live model,
// animation and meter records up to the actor sweep.
pub fn proxy(r: Records<'_>, owner: Actor) -> u32 {
    crate::actors::factory::attach(r, &super::Host, owner)
}
pub fn on_return(r: Records<'_>, actor: Actor, program: u32) {
    crate::scripts_ffi::run(r, program, 0, u32::MAX, actor.key());
}
