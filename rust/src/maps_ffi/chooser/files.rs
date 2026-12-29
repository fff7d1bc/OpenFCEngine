//! A scan borrows each native name just until the next directory read.
//! Retain only the spelling, display label and identity checked at open.
use super::Open;
use crate::maps::{
    chooser::{self, Digest, Directory, Info, MAX_NAME, Name, Unit},
    inspect::Result,
};
use alloc::vec::Vec;
use core::{
    cmp::Ordering,
    ffi::{c_char, c_int, c_void},
    ptr::NonNull,
};

#[repr(C)]
#[derive(Clone, Copy)]
struct Stamp {
    size: u64,
    #[cfg(windows)]
    updated: [u32; 2], // FILETIME, low word first
    #[cfg(not(windows))]
    seconds: i64,
    #[cfg(not(windows))]
    nanos: i64,
    #[cfg(not(windows))]
    device: u64,
    #[cfg(not(windows))]
    inode: u64,
}
const _: () = assert!(size_of::<Stamp>() == if cfg!(windows) { 16 } else { 40 });

struct Entry {
    label: Name,
    stamp: Stamp,
    // Preserve the original bytes. Locale conversion need not round trip.
    #[cfg(not(windows))]
    native: Vec<u8>,
}
impl Entry {
    fn name(&self) -> *const c_void {
        #[cfg(windows)]
        {
            self.label.as_ptr().cast()
        }
        #[cfg(not(windows))]
        {
            self.native.as_ptr().cast()
        }
    }
    fn compare(&self, other: &Entry) -> Ordering {
        // SAFETY: both owned names are terminated and use native encoding.
        unsafe { fc_map_compare(self.name(), other.name()) }.cmp(&0)
    }
    fn preferred(&self, wanted: &Name) -> bool {
        // POSIX groups case-insensitive duplicates but remembers a choice
        // only if its spelling still matches exactly.
        #[cfg(not(windows))]
        {
            &self.label == wanted
        }
        #[cfg(windows)]
        {
            // SAFETY: wanted is the empty or a previous terminated label.
            unsafe { fc_map_compare(self.name(), wanted.as_ptr().cast()) == 0 }
        }
    }
}

type Visitor = unsafe extern "C" fn(*mut c_void, *const Name, *const c_char, *const Stamp) -> c_int;
unsafe extern "C" {
    fn fc_map_refresh(folder: *mut Unit) -> c_int;
    fn fc_map_entries(folder: *const Unit, context: *mut c_void, visit: Visitor) -> c_int;
    fn fc_map_compare(left: *const c_void, right: *const c_void) -> c_int;
    fn fc_map_stream(folder: *const Unit, name: *const c_void, stamp: *const Stamp) -> *mut c_void;
    fn fc_map_reopen(
        folder: *const Unit,
        name: *const c_void,
        stamp: *const Stamp,
        pin: *mut c_void,
    ) -> c_int;
    #[cfg(not(feature = "module-tests"))]
    fn fc_map_mask(name: *const c_void, width: c_int, height: c_int, pixels: *mut u32) -> c_int;
    #[cfg(feature = "module-tests")]
    fn fc_file_identity(path: *const c_char, out: *mut u8) -> c_int;
}

// Native status codes from map_files.c. An early stop from visit carries
// its own diagnostic, which takes precedence over a directory read error.
fn status(code: c_int) -> Result {
    match code {
        0 => Ok(()),
        2 => Err(chooser::NO_FILES),
        3 => Err(c"DUPLICATE MAP FOLDERS."),
        4 => Err(c"USE A REGULAR MAP FOLDER."),
        _ => Err(c"CANNOT READ MAP FOLDER."),
    }
}

struct Scan {
    entries: Vec<Entry>,
    result: Result,
}
unsafe extern "C" fn visit(
    context: *mut c_void,
    label: *const Name,
    _native: *const c_char,
    stamp: *const Stamp,
) -> c_int {
    // SAFETY: fc_map_entries invokes this callback serially, never retains
    // context and stops at the first error. Each input lives for this call.
    let scan = unsafe { &mut *context.cast::<Scan>() };
    scan.result = (|| {
        chooser::reserve_entry(&mut scan.entries)?;
        if label.is_null() {
            return Ok(());
        }
        #[cfg(not(windows))]
        let native = {
            // SAFETY: the current dirent supplies a terminated POSIX name.
            let bytes = unsafe { core::ffi::CStr::from_ptr(_native) }.to_bytes_with_nul();
            let mut owned = Vec::new();
            owned
                .try_reserve_exact(bytes.len())
                .map_err(|_| chooser::ALLOCATION)?;
            owned.extend_from_slice(bytes);
            owned
        };
        // SAFETY: the host supplies a fully initialized, zero-padded
        // MAP_NAME_CAP label and a Stamp matching the active platform.
        let (label, stamp) = unsafe { (*label, *stamp) };
        scan.entries.push(Entry {
            label,
            stamp,
            #[cfg(not(windows))]
            native,
        });
        Ok(())
    })();
    scan.result.is_err().into()
}

pub(super) struct Files {
    folder: Name,
    entries: Vec<Entry>,
}
impl Directory for Files {
    type Handle = Open;
    fn scan() -> Result<Self> {
        let mut files = Self {
            folder: [0; MAX_NAME],
            entries: Vec::new(),
        };
        files.refresh()?;
        let mut scan = Scan {
            entries: Vec::new(),
            result: Ok(()),
        };
        // SAFETY: the native walker borrows the folder and scan only
        // during this call. It closes the iterator on every exit.
        let code = unsafe { fc_map_entries(files.folder.as_ptr(), (&raw mut scan).cast(), visit) };
        scan.result?;
        status(code)?;
        files.entries = scan.entries;
        files.entries.sort_unstable_by(Entry::compare);
        Ok(files)
    }
    fn count(&self) -> usize {
        self.entries.len()
    }
    fn equal(&self, left: usize, right: usize) -> bool {
        self.entries[left].compare(&self.entries[right]).is_eq()
    }
    fn info(&self, source: usize, preferred: &Name) -> Info {
        let entry = &self.entries[source];
        Info {
            name: entry.label,
            size: entry.stamp.size,
            preferred: entry.preferred(preferred),
        }
    }
    fn open(&self, source: usize) -> Option<Open> {
        let entry = self.entries.get(source)?;
        // SAFETY: all inputs are borrowed from this snapshot. A successful
        // result transfers a freshly opened, identity-checked stream to Open.
        NonNull::new(unsafe { fc_map_stream(self.folder.as_ptr(), entry.name(), &entry.stamp) })
            .map(Open)
    }
    fn refresh(&mut self) -> Result {
        // SAFETY: the helper writes at most MAP_NAME_CAP wide units.
        status(unsafe { fc_map_refresh(self.folder.as_mut_ptr()) })
    }
    fn stock_identity() -> Option<Digest> {
        let mut out = Digest([0; 65]);
        #[cfg(not(feature = "module-tests"))]
        let present = crate::stock_ffi::launch::identity(c"missions/Mp", &mut out.0);
        #[cfg(feature = "module-tests")]
        // SAFETY: a literal game path and space for 64 digits plus NUL.
        let present = unsafe { fc_file_identity(c"missions/Mp".as_ptr(), out.0.as_mut_ptr()) } != 0;
        present.then_some(out)
    }
}
impl Files {
    pub(super) fn reopen(&self, source: usize, pin: &Open) -> i32 {
        let Some(entry) = self.entries.get(source) else {
            return -1;
        };
        // SAFETY: names, identity and pinned stream stay valid through
        // the synchronous comparison. A new descriptor has its own cursor.
        unsafe {
            fc_map_reopen(
                self.folder.as_ptr(),
                entry.name(),
                &entry.stamp,
                pin.0.as_ptr(),
            )
        }
    }
    #[cfg(not(feature = "module-tests"))]
    pub(super) fn mask(&self, source: usize, width: i32, height: i32, pixels: &mut [u32]) -> bool {
        if width <= 0
            || height <= 0
            || (width as usize).checked_mul(height as usize) != Some(pixels.len())
        {
            return false;
        }
        let Some(entry) = self.entries.get(source) else {
            return false;
        };
        // SAFETY: the screen lends exactly width by height pixels. The
        // directory and its source entry stay pinned through this draw.
        unsafe { fc_map_mask(entry.name(), width, height, pixels.as_mut_ptr()) != 0 }
    }
}
