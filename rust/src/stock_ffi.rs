//! Probe the installed game independently of active missions and custom maps.
use core::ffi::CStr;
#[cfg(feature = "module-tests")]
use core::ffi::c_char;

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
    use crate::{
        game_files::Path,
        game_files_ffi::paths::{OpenError, ReadFile},
    };
    const MISSING: &CStr = c"FILE MISSING OR UNREADABLE.";
    let mut request = [0; 64];
    request[..9].copy_from_slice(b"missions/");
    let size = name.to_bytes().len().min(request.len() - 10);
    request[9..9 + size].copy_from_slice(&name.to_bytes()[..size]);
    let Some(path) = Path::new(CStr::from_bytes_until_nul(&request).unwrap()) else {
        return Some(MISSING);
    };
    let mut input = match ReadFile::open(&path) {
        Ok(input) => input,
        Err(OpenError::Ambiguous) => return Some(c"DUPLICATE FILENAMES. KEEP ONLY ONE COPY."),
        Err(_) => return Some(MISSING),
    };
    match input.prefix_and_length() {
        Some((header, length)) => stock::mission_problem(&header, length),
        None => Some(stock::INVALID_HEADER),
    }
}
