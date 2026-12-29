//! Bridge for the remaining C replay and startup callers.
use core::ffi::{CStr, c_char};

use crate::stock;

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_slot_file(campaign: i32, index: u32) -> *const c_char {
    u8::try_from(index)
        .ok()
        .and_then(|slot| stock::archive(campaign != 0, slot, false))
        .map_or(core::ptr::null(), CStr::as_ptr)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_stock_matches(archive: *const c_char, sha: *const c_char) -> i32 {
    // SAFETY: the replay parser has terminated both fields before this check.
    let (archive, sha) = unsafe { (CStr::from_ptr(archive), CStr::from_ptr(sha)) };
    stock::matches(archive.to_bytes(), sha.to_bytes()).into()
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_stock_digest(archive: *const c_char) -> *const c_char {
    // SAFETY: the fixture supplies a terminated archive name. The result is static.
    stock::digest(unsafe { CStr::from_ptr(archive) }.to_bytes())
        .map_or(core::ptr::null(), CStr::as_ptr)
}

#[cfg(not(feature = "module-tests"))]
pub(crate) mod launch;

#[cfg(not(feature = "module-tests"))]
pub(crate) fn mission_problem(name: &CStr) -> Option<&'static CStr> {
    unsafe extern "C" {
        fn fc_mission_header(name: *const c_char, header: *mut u8, size: *mut i64) -> i32;
    }
    use crate::{game_files::Path, game_files_ffi::paths};
    const MISSING: &CStr = c"FILE MISSING OR UNREADABLE.";
    let mut request = [0; 64];
    request[..9].copy_from_slice(b"missions/");
    let size = name.to_bytes().len().min(request.len() - 10);
    request[9..9 + size].copy_from_slice(&name.to_bytes()[..size]);
    let Some(path) = Path::new(CStr::from_bytes_until_nul(&request).unwrap()) else {
        return Some(MISSING);
    };
    let path = match paths::lookup(&path) {
        Ok(path) => path,
        Err(-1) => return Some(c"DUPLICATE FILENAMES. KEEP ONLY ONE COPY."),
        Err(_) => return Some(MISSING),
    };
    let mut header = [0; 24];
    let mut size = 0;
    // SAFETY: the resolved path is terminated. The host writes at
    // most one 24-byte header and the size of that same open file.
    match unsafe { fc_mission_header(path.as_ptr().cast(), header.as_mut_ptr(), &mut size) } {
        0 => Some(MISSING),
        _ => stock::mission_problem(&header, size),
    }
}
