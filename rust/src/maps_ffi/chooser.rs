//! Only the UI thread uses this catalogue. It owns the snapshot and
//! transfers a checked native stream into the selected mission.
#[path = "chooser/files.rs"]
mod files;
#[cfg(not(feature = "module-tests"))]
use crate::maps::chooser::{MAX_NAME, Name};
use crate::{
    exclusive::State,
    maps::{
        chooser::{ARCHIVE, Digest, File, Picker},
        inspect::Result,
    },
    stdio::Stream,
};
use core::{
    ffi::{CStr, c_char, c_int, c_void},
    ptr::{self, NonNull},
};
use files::Files;
#[cfg(not(feature = "module-tests"))]
#[path = "chooser/lan.rs"]
mod lan;
#[cfg(not(feature = "module-tests"))]
pub(crate) use lan::{LanMap, LocalPicker, lan_maps, lan_prepare};

unsafe extern "C" {
    fn fc_stream_digest(stream: *mut c_void, out: *mut u8) -> c_int;
    fn fclose(file: *mut c_void) -> c_int;
    #[cfg(feature = "module-tests")]
    fn fc_probe_map(file: *mut c_void) -> *const c_char;
}

struct Open(NonNull<c_void>);

// SAFETY: an owned FILE is transferable. No aliases are handed out.
// State serializes use until release.
unsafe impl Send for Open {}

impl Drop for Open {
    fn drop(&mut self) {
        // SAFETY: ownership of each successful fc_map_stream passes to Open.
        unsafe {
            fclose(self.0.as_ptr());
        }
    }
}

#[cfg(feature = "module-tests")]
unsafe fn diagnostic(message: *const c_char) -> Result {
    if message.is_null() {
        Ok(())
    } else {
        // SAFETY: these platform helpers only return static C string literals.
        Err(unsafe { CStr::from_ptr(message) })
    }
}
impl File for Open {
    fn validate(&mut self) -> Result {
        // SAFETY: the owned file is at the start of the mission. The picker
        // test can count parses or fail one without replacing the parser.
        #[cfg(feature = "module-tests")]
        unsafe {
            diagnostic(fc_probe_map(self.0.as_ptr()))
        }
        #[cfg(not(feature = "module-tests"))]
        unsafe {
            Stream::borrow(self.0.as_ptr(), |f| crate::maps::inspect::assault(f)).unwrap()
        }
    }

    fn digest(&mut self) -> Option<Digest> {
        let mut out = Digest([0; 65]);
        // SAFETY: caller owns the stream through the whole digest and
        // provides the exact output capacity. Ignore partial writes.
        (unsafe { fc_stream_digest(self.0.as_ptr(), out.0.as_mut_ptr()) } != 0).then_some(out)
    }
    fn rewind(&mut self) -> bool {
        // SAFETY: no other user can access this open stream.
        unsafe { Stream::borrow(self.0.as_ptr(), |f| f.seek(0)) == Some(true) }
    }
}

type Menu = Picker<Files>;
static MENU: State<Menu> = State::new(Menu::new());
fn menu<T>(f: impl FnOnce(&mut Menu) -> T) -> T {
    MENU.try_with(f).expect("nested map catalogue operation")
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_custom_count() -> c_int {
    menu(|m| m.rows.len() as c_int)
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_custom_active() -> c_int {
    menu(|m| m.active.into())
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_custom_index() -> c_int {
    menu(|m| m.choice.map_or(-1, |i| i as c_int))
}
#[cfg(not(feature = "module-tests"))]
pub(crate) fn status() -> Option<&'static CStr> {
    menu(|m| m.status)
}

// Setup reads these strings synchronously before any catalogue mutation.
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_custom_name(index: c_int) -> *const c_char {
    menu(|m| {
        m.rows
            .get(index as usize)
            .map_or(ptr::null(), |r| r.label.as_ptr().cast())
    })
}

#[cfg(not(feature = "module-tests"))]
pub(crate) fn row(index: usize) -> Option<([u8; MAX_NAME], Name)> {
    menu(|m| m.rows.get(index).map(|row| (row.label, row.name)))
}

#[cfg(not(feature = "module-tests"))]
pub(crate) fn mask(index: usize, width: i32, height: i32, pixels: &mut [u32]) -> bool {
    menu(|m| {
        let (Some(row), Some(dir)) = (m.rows.get(index), m.directory.as_ref()) else {
            return false;
        };
        dir.mask(row.source, width, height, pixels)
    })
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_custom_scan() {
    menu(Menu::scan)
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_custom_enter() {
    menu(|m| {
        m.active = true;
        m.scan();
    })
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_custom_select(index: c_int) {
    menu(|m| m.select(index as usize))
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_custom_release() {
    menu(|m| m.bound = None)
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_custom_leave() {
    menu(Menu::leave)
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_custom_prepare() -> *const c_char {
    menu(|m| m.prepare().err().map_or(ptr::null(), CStr::as_ptr))
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_custom_digest(archive: *const c_char) -> *const c_char {
    // SAFETY: the caller passes a NUL-terminated archive name or null.
    if archive.is_null() || unsafe { CStr::from_ptr(archive) } != ARCHIVE {
        return ptr::null();
    }
    menu(|m| {
        m.bound
            .as_ref()
            .map_or(ptr::null(), |b| b.digest.0.as_ptr().cast())
    })
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_custom_open() -> c_int {
    menu(|m| {
        let (Some(bound), Some(dir)) = (m.bound.as_ref(), m.directory.as_ref()) else {
            return -1;
        };
        dir.reopen(m.rows[bound.index].source, &bound.file)
    })
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_custom_find_name(
    sha: *const c_char,
    out: *mut c_char,
    cap: usize,
) -> u32 {
    if cap == 0 || out.is_null() {
        return 0;
    }
    // SAFETY: the browser provides cap writable bytes and a digest string.
    unsafe { out.write(0) }
    if sha.is_null() {
        return 0;
    }
    let Some(key) = Digest::from_c_str(unsafe { CStr::from_ptr(sha) }) else {
        return 0;
    };
    let Some((length, label)) = menu(|m| m.find(key)) else {
        return 0;
    };
    let bytes = label
        .iter()
        .position(|&b| b == 0)
        .unwrap_or(label.len())
        .min(cap - 1);
    // SAFETY: output and our local label are disjoint, leaving one byte for NUL.
    unsafe {
        ptr::copy_nonoverlapping(label.as_ptr(), out.cast(), bytes);
        out.add(bytes).write(0);
    }
    length
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_custom_replay(
    archive: *const c_char,
    sha: *const c_char,
    tagged: c_int,
    hint: u32,
) -> c_int {
    if archive.is_null() || sha.is_null() {
        return 0;
    }
    // SAFETY: both replay fields are terminated before setup.
    let archive = unsafe { CStr::from_ptr(archive) };
    let Some(key) = Digest::from_c_str(unsafe { CStr::from_ptr(sha) }) else {
        return 0;
    };
    menu(|m| m.replay(archive, key, tagged != 0, hint).into())
}
