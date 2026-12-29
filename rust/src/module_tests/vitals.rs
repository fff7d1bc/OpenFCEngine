//! Caller fixtures can force a slot recycle inside injury processing.
use crate::{actors::Actor, records::Records};

unsafe extern "C" {
    fn fc_update_meter(block: u32, index: u32, amount: u32);
    fn fc_reset_meter(meter: u32);
    fn fc_initialize_meter(key: u32, current: u32, limit: u32);
    fn fc_refresh_injury(actor: u32, previous: i32);
}

// SAFETY: each fixture receives only keys and scalar values.
pub fn meter(_: Records<'_>, block: u32, health: impl Into<i32>) {
    unsafe { fc_update_meter(block, 0, health.into() as u32) }
}
pub fn reset(_: Records<'_>, key: u32) {
    unsafe { fc_reset_meter(key) }
}
pub fn initialize(_: Records<'_>, key: u32, current: i32, limit: i32) {
    unsafe { fc_initialize_meter(key, current as u32, limit as u32) }
}
pub fn injury(_: Records<'_>, actor: Actor, previous: i32) {
    unsafe { fc_refresh_injury(actor.key(), previous) }
}
