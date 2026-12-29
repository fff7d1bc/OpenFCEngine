//! Keyboard and bitmap fixtures provide a borrowed test filesystem.
//! Archive tests still exercise the actual game file owner.
use core::{
    ffi::{CStr, c_char, c_void},
    ptr::NonNull,
};

unsafe extern "C" {
    fn fc_game_open(path: *const c_char) -> *mut c_void;
    fn fc_game_close(file: *mut c_void);
}

pub(crate) struct Input(NonNull<c_void>);
impl Input {
    pub fn as_ptr(&self) -> *mut c_void {
        self.0.as_ptr()
    }
}
impl Drop for Input {
    fn drop(&mut self) {
        // SAFETY: the provider returned this handle from its own open.
        unsafe { fc_game_close(self.as_ptr()) }
    }
}
pub(crate) fn input(name: &CStr) -> Option<Input> {
    // SAFETY: the test open consumes the terminated name synchronously.
    NonNull::new(unsafe { fc_game_open(name.as_ptr()) }).map(Input)
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_game_exists(name: *const c_char) -> i32 {
    // SAFETY: the desktop caller passes a terminated path or null.
    (!name.is_null() && super::open(unsafe { CStr::from_ptr(name) }).is_some()).into()
}
