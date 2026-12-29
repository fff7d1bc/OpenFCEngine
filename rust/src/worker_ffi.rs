//! SDL owns thread startup and the join handle. Each subsystem owns the
//! payload and decides whether a failed launch permits synchronous work.
use core::ffi::{CStr, c_char, c_void};

type Run = unsafe extern "C" fn(*mut c_void) -> i32;
unsafe extern "C" {
    fn fc_start_thread(run: Run, name: *const c_char, data: *mut c_void) -> *mut c_void;
    fn SDL_WaitThread(thread: *mut c_void, status: *mut i32);
}

/// The caller must keep the callback's data live and obey its handoff
/// protocol until join returns. Null means no callback was started.
pub unsafe fn start(run: Run, name: &'static CStr, data: *mut c_void) -> *mut c_void {
    // SAFETY: the name is static, and the payload belongs to this worker.
    unsafe { fc_start_thread(run, name.as_ptr(), data) }
}

/// Consume the sole handle returned by a successful start.
pub unsafe fn join(thread: *mut c_void) -> i32 {
    let mut status = 0;
    // SAFETY: the caller holds this live handle and does not join it again.
    unsafe { SDL_WaitThread(thread, &mut status) };
    status
}
