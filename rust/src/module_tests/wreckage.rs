//! A fixture may inspect the byte produced during a nested host call.
use crate::{actors::wreckage::CURRENT, mission::State};
type Script = extern "C" fn(u32);
type Impact = extern "C" fn(u32, u32);

static HOOKS: State<(Option<Script>, Option<Impact>)> = State::new((None, None));

#[unsafe(no_mangle)]
extern "C" fn fc_trace_wreckage(script: Option<Script>, impact: Option<Impact>) {
    HOOKS.try_with(|hooks| *hooks = (script, impact)).unwrap()
}

pub fn script(mode: u32) {
    if let Some(callback) = HOOKS.try_with(|hooks| hooks.0).unwrap() {
        callback(mode);
    }
}
pub fn impact(part: u32, effect: u8) {
    if let Some(callback) = HOOKS.try_with(|hooks| hooks.1).unwrap() {
        callback(part, effect.into());
    }
}

#[unsafe(no_mangle)]
extern "C" fn fc_wreckage_tag(kind: u32, impact: i32, part: u32, view: u32) -> u8 {
    CURRENT.tag(kind, impact != 0, part, view)
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_wreckage_samples(mode: u32, part: u32, effect: u32) {
    CURRENT.script(mode);
    CURRENT.impact(part, effect as u8);
}

#[unsafe(no_mangle)]
extern "C" fn fc_begin_wreckage_tick() {
    CURRENT.clear()
}
#[unsafe(no_mangle)]
extern "C" fn fc_wreckage_motion(value: u32) {
    CURRENT.motion(value)
}
#[unsafe(no_mangle)]
extern "C" fn fc_wreckage_rotation(basis: u32, yaw: u32, pitch: u32, roll: u32) {
    CURRENT.rotation(basis, yaw, pitch, roll)
}
