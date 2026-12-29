//! The ring-reader test controls short reads independently of native files.
use core::ffi::{CStr, c_char};

unsafe extern "C" {
    fn fc_archive_open(path: *const c_char) -> u32;
    fn fc_archive_ready() -> i32;
    fn fc_archive_begin_close() -> i32;
    fn fc_archive_close();
}

pub(super) fn open(path: &CStr) -> u32 {
    // SAFETY: the mock consumes this terminated name synchronously.
    unsafe { fc_archive_open(path.as_ptr()) }
}
pub(super) fn ready() -> bool {
    unsafe { fc_archive_ready() != 0 }
}
pub(super) fn begin_close() -> bool {
    unsafe { fc_archive_begin_close() != 0 }
}
pub(super) fn close() {
    unsafe { fc_archive_close() }
}

/// Replace SDL scheduling with the caller's deterministic completion queue.
pub(crate) mod worker {
    use super::super::BATCH;
    use core::ffi::c_void;

    // The C fixture models a delayed write and retains the destination
    // through success or a mandatory blocking drain.
    static mut DESTINATION: [u8; BATCH] = [0; BATCH];
    unsafe extern "C" {
        fn fc_archive_worker_start();
        fn fc_archive_worker_submit(offset: u32, destination: *mut c_void, bytes: u32);
        fn fc_archive_worker_finish(timeout: i32, actual: *mut u32) -> i32;
        fn fc_archive_worker_stop();
    }
    pub fn start() {
        unsafe { fc_archive_worker_start() }
    }
    pub fn submit(offset: u32, bytes: u32) {
        assert!(bytes as usize <= BATCH);
        // SAFETY: the reader serializes requests on the fixture thread.
        unsafe { fc_archive_worker_submit(offset, (&raw mut DESTINATION).cast(), bytes) }
    }
    pub fn finish(timeout: i32, consume: impl FnOnce(&[u8])) -> bool {
        let mut actual = 0;
        // SAFETY: the fixture writes a length only on completion.
        if unsafe { fc_archive_worker_finish(timeout, &mut actual) } == 0 {
            return false;
        }
        let buffer = &raw const DESTINATION;
        // SAFETY: the fixture returned the buffer. The reader completes
        // or discards it before the next request.
        let bytes = unsafe { &*buffer };
        consume(&bytes[..actual as usize]);
        true
    }
    pub fn stop() {
        unsafe { fc_archive_worker_stop() }
    }
}
