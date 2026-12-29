//! Inject a failure or a competing writer at the same point on both hosts.
use crate::exclusive::State;
use core::ffi::{CStr, c_char};

type Hook = extern "C" fn(*const c_char) -> i32;
static TEST: State<Option<Hook>> = State::new(None);

#[unsafe(no_mangle)]
extern "C" fn fc_test_profile_fault(callback: Option<Hook>) {
    TEST.try_with(|hook| *hook = callback).unwrap();
}

pub(super) fn fault(stage: &CStr) -> bool {
    let hook = TEST.try_with(|hook| *hook).unwrap();
    hook.is_some_and(|f| f(stage.as_ptr()) != 0)
}
