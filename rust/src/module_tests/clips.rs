//! Interpose the existing player and shot fixture observers on animation.
pub(crate) use crate::animation::Start;
use crate::{actors::Actor, records::Records};

unsafe extern "C" {
    fn fc_clip_select(track: u32, index: u32, request: u32, flags: u8) -> u32;
    fn fc_clip_initialize(header: u32, track: u32, forward: i32, index: u32);
    fn fc_clip_step(actor: u32, track: u32, elapsed: u32, selector: u32) -> u32;
    fn fc_frame_bounds(shape: u32, frame: u32);
}

pub struct Playback(pub u32);

// SAFETY: each fixture owns its live actor and mapped records, and the
// callbacks keep no references to the records between calls.
impl Playback {
    pub fn start(self, _: Records<'_>, index: u32, start: Start, flags: u8) -> u32 {
        let request = match start {
            Start::Reverse => u32::MAX,
            Start::Forward => 1,
            Start::Follow => 2,
        };
        unsafe { fc_clip_select(self.0, index, request, flags) }
    }
    pub fn initialize(self, _: Records<'_>, header: u32, start: Start, index: u32) {
        unsafe { fc_clip_initialize(header, self.0, i32::from(start != Start::Reverse), index) }
    }
    pub fn step(self, _: Records<'_>, actor: Option<Actor>, elapsed: u32, selector: u32) -> u32 {
        unsafe { fc_clip_step(actor.map_or(0, Actor::key), self.0, elapsed, selector) }
    }
}

pub fn bounds(_: Records<'_>, shape: u32, frame: u32) {
    unsafe { fc_frame_bounds(shape, frame) }
}

use crate::{animation, records::enter};
// SAFETY for these four entries: the synchronous caller owns the track,
// its mission model and, when nonzero, its actor's live inbox.
#[unsafe(no_mangle)]
extern "C" fn real_clip_select(state: u32, index: u32, request: u32, flags: u8) -> u32 {
    unsafe {
        enter(|r| animation::Playback(state).start(r, index, Start::from_request(request), flags))
    }
}

#[unsafe(no_mangle)]
extern "C" fn real_clip_initialize(header: u32, state: u32, forward: i32, index: u32) {
    let start = if forward != 0 {
        Start::Forward
    } else {
        Start::Reverse
    };
    unsafe { enter(|r| animation::Playback(state).initialize(r, header, start, index)) }
}

#[unsafe(no_mangle)]
extern "C" fn real_clip_step(actor: u32, state: u32, elapsed: u32, selector: u32) -> u32 {
    unsafe { enter(|r| animation::Playback(state).step(r, Actor::at(actor), elapsed, selector)) }
}

#[unsafe(no_mangle)]
extern "C" fn real_frame_bounds(shape: u32, frame: u32) {
    unsafe { enter(|r| animation::bounds(r, shape, frame)) }
}
