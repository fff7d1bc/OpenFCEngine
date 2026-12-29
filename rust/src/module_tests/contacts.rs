//! C callers pass 32-bit arena keys. Both queries finish synchronously.
use crate::{contacts, records::enter};

#[unsafe(no_mangle)]
pub extern "C" fn fc_model_overlap(first: u32, second: u32) -> u32 {
    // SAFETY: the simulation thread owns the live shapes and model data.
    unsafe { enter(|r| contacts::model_overlap(r, first, second)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn fc_flight_height(position: u32) -> u32 {
    // SAFETY: the mission holds the height grid throughout this call.
    unsafe { enter(|r| crate::terrain::flight::height(r, position)) }
}

mod trace {
    use crate::mission::State;
    type Callback = extern "C" fn(u32, u32, u32, u32);
    static HOOK: State<Option<Callback>> = State::new(None);

    #[unsafe(no_mangle)]
    extern "C" fn fc_trace_contacts(callback: Option<Callback>) {
        HOOK.try_with(|hook| *hook = callback).unwrap();
    }
    pub fn event(kind: u32, a: u32, b: u32, c: u32) {
        if let Some(callback) = HOOK.try_with(|hook| *hook).unwrap() {
            callback(kind, a, b, c);
        }
    }
}
pub use trace::event as observe;
