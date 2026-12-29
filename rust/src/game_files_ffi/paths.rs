//! Translate PC requests before native directory enumeration. Startup uses
//! the negative ambiguity result to distinguish duplicates from missing maps.
use crate::game_files::{CAPACITY, Path};
use core::ffi::{CStr, c_char, c_void};

unsafe extern "C" {
    pub(crate) fn fopen(path: *const c_char, mode: *const c_char) -> *mut c_void;
    pub(crate) fn fclose(file: *mut c_void) -> i32;
    fn fc_resolve_game_path(file: *const c_char, path: *mut c_char, capacity: usize) -> i32;
}

pub fn lookup(path: &Path) -> Result<[u8; CAPACITY], i32> {
    let mut buffer = [0; CAPACITY];
    // SAFETY: the source is terminated and the output has its declared capacity.
    let found = unsafe {
        fc_resolve_game_path(
            path.name().as_ptr(),
            buffer.as_mut_ptr().cast(),
            buffer.len(),
        )
    };
    if found == 1 { Ok(buffer) } else { Err(found) }
}

pub fn resolve(path: &Path) -> Option<[u8; CAPACITY]> {
    lookup(path).ok()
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
        let stream = fopen(dest, c"rb".as_ptr());
        if stream.is_null() {
            return false;
        }
        fclose(stream);
        true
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
