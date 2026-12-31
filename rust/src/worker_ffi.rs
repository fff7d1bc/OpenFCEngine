//! SDL starts and waits for each worker. The subsystem signals shutdown
//! before joining, since only it knows how to wake a blocked worker.
use alloc::boxed::Box;
use core::{
    ffi::{CStr, c_char, c_void},
    ptr::NonNull,
};

type Run = unsafe extern "C" fn(*mut c_void) -> i32;
unsafe extern "C" {
    fn fc_start_thread(run: Run, name: *const c_char, data: *mut c_void) -> *mut c_void;
    fn SDL_WaitThread(thread: *mut c_void, status: *mut i32);
    #[cfg(not(feature = "module-tests"))]
    fn SDL_GetThreadState(thread: *mut c_void) -> i32;
}

#[repr(transparent)]
#[must_use = "signal shutdown if needed, then join the worker"]
pub(crate) struct Thread(NonNull<c_void>);

// SAFETY: SDL permits a different thread to wait for this worker. Only the
// owner can consume the handle. No worker ever receives its own handle.
unsafe impl Send for Thread {}

impl Thread {
    /// The caller must keep data live through join, including when the
    /// callback starts late. On failure SDL has not invoked the callback.
    pub(crate) unsafe fn start(run: Run, name: &'static CStr, data: *mut c_void) -> Option<Self> {
        // SAFETY: the name is static, and the caller owns the data protocol.
        NonNull::new(unsafe { fc_start_thread(run, name.as_ptr(), data) }).map(Self)
    }

    /// Transfer one job to SDL. A refused launch drops it on this thread.
    pub(crate) fn spawn<F>(name: &'static CStr, job: F) -> Option<Self>
    where
        F: FnOnce() -> i32 + Send + 'static,
    {
        unsafe extern "C" fn run<F: FnOnce() -> i32>(data: *mut c_void) -> i32 {
            // SAFETY: on success SDL calls this exactly once with the box below.
            let job = unsafe { Box::from_raw(data.cast::<F>()) };
            job()
        }

        let data = Box::into_raw(Box::new(job));
        // SAFETY: the box belongs to the callback as soon as the thread
        // starts. No caller stack references can outlive their owners here.
        let thread = unsafe { Self::start(run::<F>, name, data.cast()) };
        if thread.is_none() {
            // SAFETY: SDL refused the launch. The box is still ours.
            unsafe { drop(Box::from_raw(data)) }
        }
        thread
    }

    #[cfg(not(feature = "module-tests"))]
    pub(crate) fn is_finished(&self) -> bool {
        const SDL_THREAD_COMPLETE: i32 = 3;
        // SAFETY: the handle stays valid until its owner joins the worker.
        unsafe { SDL_GetThreadState(self.0.as_ptr()) == SDL_THREAD_COMPLETE }
    }

    pub(crate) fn join(self) -> i32 {
        let mut status = 0;
        // SAFETY: this consumes the only handle. SDL releases it on return.
        unsafe { SDL_WaitThread(self.0.as_ptr(), &mut status) };
        status
    }
}
