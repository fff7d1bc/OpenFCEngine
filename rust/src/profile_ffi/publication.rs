//! Write and close a temporary sibling before publishing the new record.
//! Report whether publication succeeded even on a late error. The preference
//! owner needs that distinction when choosing which files to roll back.
use super::{Store, result};
use crate::{
    profile::{Error, Result, WriteError},
    stdio::Text,
};
use core::{
    ffi::{CStr, c_char},
    fmt::Write,
    sync::atomic::{AtomicU32, Ordering},
};

#[cfg(feature = "module-tests")]
use super::probe::fault;
#[cfg(not(feature = "module-tests"))]
fn fault(_: &CStr) -> bool {
    false
}

#[cfg(windows)]
#[repr(C)]
struct Pending {
    file: *mut core::ffi::c_void,
    target: [u16; 4096],
    temp: [u16; 4096],
}
#[cfg(not(windows))]
#[repr(C)]
struct Pending {
    dir: i32,
    file: i32,
}

// profile_files.c fills these fields. On POSIX, the directory stays open
// after the file closes for publication, temporary link cleanup and fsync.
const _: () = {
    use core::mem::offset_of;
    #[cfg(windows)]
    {
        assert!(size_of::<Pending>() == 16392 && align_of::<Pending>() == 8);
        assert!(offset_of!(Pending, file) == 0 && offset_of!(Pending, target) == 8);
        assert!(offset_of!(Pending, temp) == 8200);
    }
    #[cfg(not(windows))]
    {
        assert!(size_of::<Pending>() == 8 && align_of::<Pending>() == 4);
        assert!(offset_of!(Pending, dir) == 0 && offset_of!(Pending, file) == 4);
    }
};

unsafe extern "C" {
    fn fc_profile_target(
        store: *const Store,
        name: *const c_char,
        overwrite: i32,
        pending: *mut Pending,
        pid: *mut u32,
    ) -> i32;
    fn fc_profile_create(pending: *mut Pending, store: *const Store, temp: *const c_char) -> i32;
    fn fc_profile_put(pending: *const Pending, bytes: *const u8, len: u32) -> i32;
    fn fc_profile_publish(
        pending: *const Pending,
        name: *const c_char,
        temp: *const c_char,
        overwrite: i32,
    ) -> i32;
    fn fc_profile_discard(pending: *const Pending, temp: *const c_char) -> i32;
    #[cfg(not(windows))]
    fn close(fd: i32) -> i32;
    #[cfg(not(windows))]
    fn fsync(fd: i32) -> i32;
}
#[cfg(windows)]
unsafe extern "system" {
    fn CloseHandle(file: *mut core::ffi::c_void) -> i32;
    fn FlushFileBuffers(file: *mut core::ffi::c_void) -> i32;
}

#[cfg(not(windows))]
impl Drop for Pending {
    fn drop(&mut self) {
        // SAFETY: only a successful target probe yields a Pending.
        unsafe {
            close(self.dir);
        }
    }
}

impl Pending {
    fn begin(store: &Store, name: &CStr, overwrite: bool) -> Result<(Self, u32)> {
        let mut pending = core::mem::MaybeUninit::zeroed();
        let mut pid = 0;
        // SAFETY: the native probe checks the destination without truncating
        // it. Success pins its absolute path or transfers a directory fd.
        unsafe {
            result(fc_profile_target(
                store,
                name.as_ptr(),
                overwrite.into(),
                pending.as_mut_ptr(),
                &mut pid,
            ))?;
            Ok((pending.assume_init(), pid))
        }
    }

    fn reserve(
        &mut self,
        store: &Store,
        _name: &CStr,
        pid: u32,
        buffer: &mut [u8; 96],
    ) -> Result<()> {
        static SERIAL: AtomicU32 = AtomicU32::new(0);
        for _ in 0..64 {
            buffer.fill(0);
            let id = SERIAL.fetch_add(1, Ordering::Relaxed).wrapping_add(1);
            // Windows must fit beside audio.fcp even at the path limit.
            #[cfg(windows)]
            write!(Text(buffer), ".{:08x}", pid ^ id).map_err(|_| Error::Invalid)?;
            #[cfg(not(windows))]
            write!(
                Text(buffer),
                ".{}.tmp-{pid}-{id}",
                _name.to_str().map_err(|_| Error::Invalid)?
            )
            .map_err(|_| Error::Invalid)?;
            let temp = CStr::from_bytes_until_nul(buffer).map_err(|_| Error::Invalid)?;
            // SAFETY: use an exclusive create in this store. Failure
            // leaves no open file and never grants cleanup permission.
            match result(unsafe { fc_profile_create(self, store, temp.as_ptr()) }) {
                Ok(()) => return Ok(()),
                Err(Error::Exists) => continue,
                Err(why) => return Err(why),
            }
        }
        Err(Error::Io)
    }

    fn write_and_close(&self, bytes: &[u8]) -> Result {
        // SAFETY: reserve handed us the only open handle. It is closed
        // exactly once even after a short write or a failed flush.
        let written = unsafe { fc_profile_put(self, bytes.as_ptr(), bytes.len() as u32) } != 0
            && !fault(c"after-write");
        #[cfg(windows)]
        let (flushed, closed) = unsafe {
            (
                written && FlushFileBuffers(self.file) != 0 && !fault(c"after-flush"),
                CloseHandle(self.file) != 0,
            )
        };
        #[cfg(not(windows))]
        let (flushed, closed) = unsafe {
            (
                written && fsync(self.file) == 0 && !fault(c"after-flush"),
                close(self.file) == 0,
            )
        };
        if flushed && closed && !fault(c"before-replace") {
            Ok(())
        } else {
            Err(Error::Io)
        }
    }

    fn discard(&self, temp: &CStr) -> bool {
        // SAFETY: only remove a sibling created by this transaction.
        unsafe { fc_profile_discard(self, temp.as_ptr()) != 0 }
    }
}

pub(super) fn write(
    store: &Store,
    name: &CStr,
    record: &[u8],
    overwrite: bool,
) -> core::result::Result<(), WriteError> {
    let early = |reason| WriteError {
        reason,
        published: false,
    };
    let late = || WriteError {
        reason: Error::Io,
        published: true,
    };
    let (mut pending, pid) = Pending::begin(store, name, overwrite).map_err(early)?;
    let mut buffer = [0; 96];
    pending
        .reserve(store, name, pid, &mut buffer)
        .map_err(early)?;
    let temp = CStr::from_bytes_until_nul(&buffer).unwrap();
    if let Err(why) = pending.write_and_close(record).and_then(|()| {
        // SAFETY: both names stay live. The OS arbitrates races at
        // publication, including a new competing no-overwrite save.
        result(unsafe {
            fc_profile_publish(&pending, name.as_ptr(), temp.as_ptr(), overwrite.into())
        })
    }) {
        pending.discard(temp);
        return Err(early(why));
    }

    // Publication succeeded. A no-overwrite POSIX publish creates a
    // second hard link. If removing the temporary name fails, try once
    // more for cleanup but still report the original error.
    #[cfg(not(windows))]
    if !overwrite && !pending.discard(temp) {
        pending.discard(temp);
        return Err(late());
    }
    if fault(c"after-replace") {
        return Err(late());
    }
    #[cfg(not(windows))]
    // SAFETY: Pending still owns its open parent directory.
    if unsafe { fsync(pending.dir) } != 0 {
        return Err(late());
    }
    Ok(())
}
