//! A single stream follows the reader from shared resources to the selected
//! mission. Stop accepting requests before joining any outstanding read.
use super::File;
use crate::exclusive::State;
use core::ffi::{CStr, c_int, c_long, c_void};

use core::sync::atomic::{AtomicPtr, Ordering};

// Publication is separate from main-thread ownership. The worker can
// begin its queued read while the game thread marks the file closing.
static CURRENT: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
struct Archive {
    file: Option<File>,
    closing: bool,
}
static ARCHIVE: State<Archive> = State::new(Archive {
    file: None,
    closing: false,
});

unsafe extern "C" {
    fn fseek(file: *mut c_void, offset: c_long, origin: c_int) -> c_int;
    fn ftell(file: *mut c_void) -> c_long;
    fn fread(out: *mut u8, size: usize, count: usize, file: *mut c_void) -> usize;
}

pub fn open(name: &CStr) -> u32 {
    close();
    let Some(file) = super::open(name) else {
        return 0;
    };
    // SAFETY: take the size and rewind before sharing with the worker.
    // Keep the host long limit of the original archive API on Windows.
    let length = unsafe {
        let handle = file.as_ptr();
        if fseek(handle, 0, 2) != 0 {
            return 0;
        }
        let Ok(length) = u32::try_from(ftell(handle)) else {
            return 0;
        };
        if fseek(handle, 0, 0) != 0 {
            return 0;
        }
        length
    };
    CURRENT.store(file.as_ptr(), Ordering::Release);
    ARCHIVE.try_with(|a| a.file = Some(file)).unwrap();
    length
}

pub fn ready() -> bool {
    ARCHIVE
        .try_with(|a| a.file.is_some() && !a.closing)
        .unwrap()
}

pub fn begin_close() -> bool {
    ARCHIVE
        .try_with(|a| {
            a.closing = true;
            a.file.is_some()
        })
        .unwrap()
}

/// The reader has already collected its last completion when it reaches here.
pub fn close() {
    CURRENT.store(core::ptr::null_mut(), Ordering::Release);
    let old = ARCHIVE
        .try_with(|a| {
            a.closing = false;
            a.file.take()
        })
        .unwrap();
    drop(old);
}

/// The caller owns a writable buffer of at least amount bytes. The game
/// thread keeps this stream live until collection, even during begin_close.
#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_archive_read"))]
pub unsafe extern "C" fn read(offset: u32, destination: *mut c_void, amount: u32) -> u32 {
    if amount == 0 {
        return 0;
    }
    let file = CURRENT.load(Ordering::Acquire);
    if file.is_null() {
        return 0;
    }
    // SAFETY: the single worker owns positioning and reads until completion.
    // The PC reader still reports bytes at the old position if a signed
    // seek fails. Its own ring decides how to handle short reads.
    unsafe {
        fseek(file, c_long::from(offset as i32), 0);
        fread(destination.cast(), 1, amount as usize, file) as u32
    }
}

#[cfg(feature = "module-tests")]
mod fixture {
    use super::*;
    use core::ffi::c_char;

    #[unsafe(no_mangle)]
    unsafe extern "C" fn real_archive_open(name: *const c_char) -> u32 {
        // SAFETY: the native game-files fixture supplies a terminated name.
        open(unsafe { CStr::from_ptr(name) })
    }
    #[unsafe(no_mangle)]
    extern "C" fn real_archive_ready() -> i32 {
        ready().into()
    }
    #[unsafe(no_mangle)]
    extern "C" fn real_archive_begin_close() -> i32 {
        begin_close().into()
    }
    #[unsafe(no_mangle)]
    extern "C" fn real_archive_close() {
        close()
    }
}
