//! Resolve the physical spelling once and give each read-only stream one
//! owner. A probe does not consume the custom map or begin a game visit.
use crate::game_files::{CAPACITY, Path};
use core::{
    ffi::{CStr, c_char, c_void},
    ptr::NonNull,
};

unsafe extern "C" {
    fn fopen(path: *const c_char, mode: *const c_char) -> *mut c_void;
    fn fclose(file: *mut c_void) -> i32;
    fn fc_resolve_game_path(file: *const c_char, path: *mut c_char, capacity: usize) -> i32;
}

pub(crate) enum OpenError {
    Missing,
    Ambiguous,
    Unreadable,
}

pub(crate) struct ReadFile(Option<NonNull<c_void>>);

impl ReadFile {
    pub(crate) fn open(path: &Path) -> Result<Self, OpenError> {
        let mut buffer = [0; CAPACITY];
        // SAFETY: the source is terminated and the output has its declared capacity.
        let found = unsafe {
            fc_resolve_game_path(
                path.name().as_ptr(),
                buffer.as_mut_ptr().cast(),
                buffer.len(),
            )
        };
        match found {
            -1 => Err(OpenError::Ambiguous),
            1 => {
                let name =
                    CStr::from_bytes_until_nul(&buffer).map_err(|_| OpenError::Unreadable)?;
                Self::physical(name).ok_or(OpenError::Unreadable)
            }
            _ => Err(OpenError::Missing),
        }
    }

    fn physical(name: &CStr) -> Option<Self> {
        // SAFETY: both strings are terminated. This call transfers the
        // new FILE from the same C runtime that will close it.
        unsafe { Self::adopt(fopen(name.as_ptr(), c"rb".as_ptr())) }
    }

    /// Take sole ownership of a fresh binary FILE or reject a null handle.
    pub(super) unsafe fn adopt(file: *mut c_void) -> Option<Self> {
        NonNull::new(file).map(|file| Self(Some(file)))
    }

    pub(crate) fn as_ptr(&self) -> *mut c_void {
        self.0.expect("open input").as_ptr()
    }

    /// Keep a short read distinct from an unknown file length. Never look
    /// up the name again between reading the prefix and measuring the file.
    #[cfg(not(feature = "module-tests"))]
    pub(crate) fn prefix_and_length<const N: usize>(&mut self) -> Option<([u8; N], i64)> {
        // SAFETY: we hold the sole input throughout the bounded read and seek.
        unsafe {
            crate::stdio::Stream::borrow(self.as_ptr(), |stream| {
                let mut header = [0; N];
                if !stream.read(&mut header) {
                    return None;
                }
                Some((header, stream.length().unwrap_or(-1)))
            })
        }
        .flatten()
    }

    // Only the archive owner needs to close before retiring its live count.
    pub(super) fn close(&mut self) -> bool {
        // SAFETY: taking the sole handle excludes all subsequent closes.
        self.0
            .take()
            .is_none_or(|file| unsafe { fclose(file.as_ptr()) == 0 })
    }

    #[cfg(not(feature = "module-tests"))]
    pub(crate) fn finish(mut self) -> bool {
        self.close()
    }
}

impl Drop for ReadFile {
    fn drop(&mut self) {
        self.close();
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_game_file_path(
    requested: *const c_char,
    dest: *mut c_char,
    capacity: usize,
) -> i32 {
    if requested.is_null() || dest.is_null() {
        return 0;
    }
    // SAFETY: the desktop supplies a terminated request. Copy all accepted
    // components before touching the destination, which may alias the input.
    let Some(path) = Path::new(unsafe { CStr::from_ptr(requested) }) else {
        return 0;
    };
    unsafe { fc_resolve_game_path(path.name().as_ptr(), dest, capacity) }
}

pub unsafe fn movie(requested: &CStr, dest: *mut c_char, capacity: usize) -> bool {
    let Some(path) = Path::new(requested) else {
        return false;
    };
    // SAFETY: the caller holds a writable output of the declared capacity.
    // Success returns the physical spelling and a trailing NUL.
    unsafe {
        if fc_resolve_game_path(path.name().as_ptr(), dest, capacity) != 1 {
            return false;
        }
        ReadFile::physical(CStr::from_ptr(dest)).is_some()
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn real_game_movie_path(
    requested: *const c_char,
    dest: *mut c_char,
    capacity: usize,
) -> i32 {
    if requested.is_null() || dest.is_null() {
        return 0;
    }
    // SAFETY: the game-files caller owns both buffers for this call.
    unsafe { movie(CStr::from_ptr(requested), dest, capacity).into() }
}
