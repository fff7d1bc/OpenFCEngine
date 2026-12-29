//! Windows callers supply terminated names and storage for FC_OUTPUT_CAP units.
use super::output_path::{CAPACITY, DIRECTORY, join};
use core::ffi::{CStr, c_char};

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_output_join(
    directory: *const u16,
    relative: *const c_char,
    out: *mut u16,
) -> i32 {
    if directory.is_null() || relative.is_null() || out.is_null() {
        return 0;
    }
    // SAFETY: the directory comes from a native wide string. Bound even
    // the length scan by the working-directory limit.
    let Some(end) = (0..DIRECTORY).find(|&n| unsafe { directory.add(n).read() } == 0) else {
        return 0;
    };
    let root = unsafe { core::slice::from_raw_parts(directory, end) };
    let name = unsafe { CStr::from_ptr(relative) }.to_bytes();
    let mut path = [0; CAPACITY];
    let Some(n) = join(root, name, &mut path) else {
        return 0;
    };
    // SAFETY: publish only a complete result. All input borrows have ended
    // and the local staging array is disjoint from the caller's storage.
    unsafe { out.copy_from_nonoverlapping(path.as_ptr(), n) }
    1
}
