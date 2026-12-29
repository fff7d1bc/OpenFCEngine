//! Pilot turns, pickups and assists share the same meter and injury
//! rules. Private caller tests can intercept a transition
//! and forward to the real implementation, even during nested release.
use crate::{records::Records, vitals};

#[cfg(feature = "module-tests")]
use crate::{actors::Actor, records::enter};

fn play_alarm(r: Records<'_>, block: u32, index: u32, amount: i32) {
    if let Some((cue, owner)) = vitals::update(r, block, index, amount) {
        crate::sound::event(cue.into(), owner)
    }
}

// SAFETY for the host entries: the simulation thread owns these
// records until the call returns, including during sound playback.
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_clear_player_overrides() {
    unsafe { enter(|r| r.set_u16(0x511f60, 0)) }
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_reset_meter")]
extern "C" fn fc_reset_meter(meter: u32) {
    unsafe { enter(|r| vitals::reset(r, meter)) }
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_initialize_meter")]
extern "C" fn fc_initialize_meter(meter: u32, current: u32, limit: u32) {
    unsafe { enter(|r| vitals::initialize(r, meter, current as i32, limit as i32)) }
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_update_meter")]
extern "C" fn fc_update_meter(block: u32, index: u32, amount: u32) {
    unsafe { enter(|r| play_alarm(r, block, index, amount as i32)) }
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_refresh_injury")]
extern "C" fn fc_refresh_injury(key: u32, previous: i32) {
    if let Some(actor) = Actor::at(key) {
        unsafe { enter(|r| vitals::injury(r, actor, previous)) }
    }
}

#[cfg(not(feature = "module-tests"))]
pub fn meter(r: Records<'_>, block: u32, amount: impl Into<i32>) {
    play_alarm(r, block, 0, amount.into());
}

#[cfg(feature = "module-tests")]
pub use crate::module_tests::vitals::{initialize, injury, meter, reset};
#[cfg(not(feature = "module-tests"))]
pub use crate::vitals::{initialize, injury, reset};
