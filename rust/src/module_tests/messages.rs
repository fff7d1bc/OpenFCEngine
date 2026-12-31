//! Observe calls whose handlers moved into the engine. A fixture can
//! change the second actor after the first handler has returned.
use crate::{actors_ffi::Call, mission::State, records::Records};
type Start = extern "C" fn(u32, Call);
type Finish = extern "C" fn(u32, Call, u32);
static OBSERVER: State<Option<(Start, Finish)>> = State::new(None);
type Local = fn(Records<'_>, u32, Call) -> Option<u32>;
static LOCAL: State<Option<Local>> = State::new(None);

pub fn deliver(r: Records<'_>, handler: u32, call: Call) -> Option<u32> {
    let local = LOCAL.try_with(|x| *x).unwrap()?;
    local(r, handler, call)
}

pub fn surface(call: Call) {
    unsafe extern "C" {
        fn fc_surface_player_hit(call: Call) -> u32;
    }
    // SAFETY: the fixture either handles this borrowed impact or forwards it.
    unsafe {
        fc_surface_player_hit(call);
    }
}

#[unsafe(no_mangle)]
extern "C" fn fc_trace_delivery(before: Start, after: Finish) {
    LOCAL
        .try_with(|x| *x = Some(crate::actors_ffi::pilots::deliver))
        .unwrap();
    OBSERVER.try_with(|o| *o = Some((before, after))).unwrap()
}
pub fn start(handler: u32, call: Call) {
    if let Some((before, _)) = OBSERVER.try_with(|o| *o).unwrap() {
        before(handler, call)
    }
}
pub fn finish(handler: u32, call: Call, result: u32) {
    if let Some((_, after)) = OBSERVER.try_with(|o| *o).unwrap() {
        after(handler, call, result)
    }
}

/// A caller fixture can supply a trap, or trace and forward the same
/// payload to real_common_actor_method without linking unrelated services.
pub fn common(call: Call) -> u32 {
    unsafe extern "C" {
        fn fc_common_actor_method(call: Call) -> u32;
    }
    // SAFETY: the fixture borrows only the supplied synchronous message.
    unsafe { fc_common_actor_method(call) }
}
