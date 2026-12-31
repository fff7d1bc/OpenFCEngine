//! Windows holds the ledger and its parent directory exclusively during
//! each operation. The browser, recording writer and queue never retain
//! a file pointer or a borrowed ledger entry across operations.
use crate::{
    file_crc::crc32,
    replay::catalogue::{CURRENT, Entry, ReplayFile},
    retention::{self, Ledger, Owned},
    stdio::Stream,
};
use core::{
    ffi::{c_char, c_int, c_void},
    ptr::{self, NonNull},
    slice,
};

type Handle = *mut c_void;
#[repr(C)]
#[derive(Default)]
struct Identity {
    directory: u64,
    id: u64,
    volume: u32,
    missing: i32,
    fresh: i32,
}

unsafe extern "C" {
    fn fc_lock_retention(
        folder: *const c_char,
        create: i32,
        observed: *mut Identity,
        data: *mut *mut Ledger,
    ) -> Handle;
    fn fc_unlock_retention(lock: Handle);
    fn fc_store_retention(lock: Handle, data: *const Ledger) -> i32;
    fn fc_new_retention_ticket() -> u64;
    fn fc_prepare_removal(
        folder: *const c_char,
        entry: *const ReplayFile,
        pin: Handle,
        digest: *mut u8,
    ) -> Handle;
    fn fc_finish_removal(
        guard: Handle,
        pin: Handle,
        entry: *const ReplayFile,
        digest: *const u8,
    ) -> i32;
    fn fc_retire_recording(lock: Handle, entry: *const ReplayFile, digest: *const u8);
    fn fc_pin_written_match(lock: Handle, writer: Handle, item: *const Owned) -> Handle;
    fn fc_final_match_identity(pin: Handle, volume: u32, item: *mut Owned) -> i32;
    fn fc_stream_digest(stream: Handle, out: *mut u8) -> c_int;
    fn fclose(file: Handle) -> c_int;
}

enum Problem {
    Missing,
    Unavailable,
}

struct Lock {
    handle: NonNull<c_void>,
    bytes: NonNull<Ledger>,
}
impl Drop for Lock {
    fn drop(&mut self) {
        // SAFETY: this unique token owns the allocation and both handles.
        unsafe { fc_unlock_retention(self.handle.as_ptr()) }
    }
}
fn checksum(ledger: &mut Ledger) -> u32 {
    ledger.checksum = 0;
    // SAFETY: Ledger and Owned use only initialized integer fields, with
    // all historical padding explicit. Both layouts have size assertions.
    let bytes =
        unsafe { slice::from_raw_parts(ptr::from_ref(ledger).cast::<u8>(), size_of::<Ledger>()) };
    crc32(bytes)
}
fn store(lock: NonNull<c_void>, ledger: &mut Ledger) -> bool {
    ledger.checksum = checksum(ledger);
    // SAFETY: the owner holds the ledger exclusively through the durable write.
    unsafe { fc_store_retention(lock.as_ptr(), ledger) != 0 }
}

impl Lock {
    fn open(create: bool) -> Result<Self, Problem> {
        let mut identity = Identity::default();
        let mut data = ptr::null_mut();
        // SAFETY: on success the OS returns one live lock and the address
        // of a complete, read or zero-initialized ledger owned by that lock.
        let raw =
            unsafe { fc_lock_retention(CURRENT.as_ptr(), create.into(), &mut identity, &mut data) };
        let Some(handle) = NonNull::new(raw) else {
            return Err(if identity.missing != 0 {
                Problem::Missing
            } else {
                Problem::Unavailable
            });
        };
        let mut lock = Self {
            handle,
            bytes: NonNull::new(data).expect("locked ledger bytes"),
        };
        let ledger = lock.edit();
        if identity.fresh != 0 {
            ledger.initialize(identity.directory, identity.volume, identity.id);
        } else if ledger.checksum != checksum(ledger)
            || !ledger.valid(identity.directory, identity.volume, identity.id)
        {
            return Err(Problem::Unavailable);
        }
        Ok(lock)
    }
    fn read(&self) -> &Ledger {
        // SAFETY: the lock owns this aligned, initialized allocation.
        unsafe { self.bytes.as_ref() }
    }
    fn edit(&mut self) -> &mut Ledger {
        // SAFETY: one mutable access under an exclusive lock.
        unsafe { self.bytes.as_mut() }
    }
    fn save(&mut self) -> bool {
        store(self.handle, self.edit())
    }
    fn enroll(&mut self, item: Owned) {
        let handle = self.handle;
        if let Some((entry, digest)) = self.edit().enroll(item, |queue| store(handle, queue)) {
            // SAFETY: only a durable update can release a victim. The host
            // reopens by exact identity, verifies the digest and removes
            // through that same exclusive handle.
            unsafe { fc_retire_recording(handle.as_ptr(), &entry, digest.as_ptr()) }
        }
    }
}

pub(crate) fn limit() -> u32 {
    match Lock::open(false) {
        Ok(lock) => lock.read().limit,
        Err(Problem::Missing) => 0,
        Err(Problem::Unavailable) => retention::UNKNOWN,
    }
}
pub(crate) fn set_limit(limit: u32) -> bool {
    if !retention::supported(limit) {
        return false;
    }
    let mut ticket = 0;
    if limit != 0 {
        // SAFETY: the OS supplies a fresh value, or zero on failure.
        ticket = unsafe { fc_new_retention_ticket() };
        if ticket == 0 {
            return false;
        }
    }
    let mut lock = match Lock::open(limit != 0) {
        Ok(lock) => lock,
        Err(Problem::Missing) => return limit == 0,
        Err(Problem::Unavailable) => return false,
    };
    if limit == lock.read().limit {
        return true;
    }
    lock.edit().reset(limit, ticket);
    lock.save()
}

pub(crate) fn tracked(entry: &Entry) -> i32 {
    if !retention::trackable(entry) {
        return 0;
    }
    match Lock::open(false) {
        Ok(lock) => lock.read().index(&entry.source).is_some().into(),
        Err(Problem::Missing) => 0,
        Err(Problem::Unavailable) => -1,
    }
}
pub(crate) fn keep(entry: &Entry) -> bool {
    if !retention::trackable(entry) {
        return false;
    }
    let Ok(mut lock) = Lock::open(false) else {
        return false;
    };
    let Some(index) = lock.read().index(&entry.source) else {
        return false;
    };
    lock.edit().forget(index);
    lock.save()
}

pub(crate) fn start() -> u64 {
    Lock::open(false).map_or(0, |lock| lock.read().ticket)
}

struct Pin(NonNull<c_void>);
impl Drop for Pin {
    fn drop(&mut self) {
        // SAFETY: this private read stream never escapes enrollment.
        unsafe { fclose(self.0.as_ptr()) };
    }
}
impl Pin {
    fn eligible(&mut self, digest: &mut [u8; 65]) -> bool {
        let file = self.0.as_ptr();
        // SAFETY: this stream is held exclusively during validation.
        let valid = unsafe {
            Stream::borrow(file, |file| {
                let at = file.tell();
                if at < 0 {
                    return false;
                }
                let record = crate::replay_ffi::inspect(file, false, None, None);
                file.seek(at) && record.as_ref().is_some_and(retention::eligible) && file.seek(0)
            })
        };
        // SAFETY: the rewind succeeded, and the digest field has room
        // for the full printable SHA-256 and its terminator.
        valid == Some(true) && unsafe { fc_stream_digest(file, digest.as_mut_ptr()) != 0 }
    }
}

/// Consume the live writer after the worker has joined. A missing ledger or
/// a stale ticket affects cleanup only. Never report that as recording loss.
pub(crate) unsafe fn close(ticket: u64, writer: Handle, path: &[u8], bytes: u32) -> i32 {
    let candidate = retention_candidate(ticket, path, bytes);
    let Some((mut lock, mut item)) = candidate else {
        // SAFETY: ownership of this stream was transferred by the writer.
        return unsafe { fclose(writer) };
    };
    // SAFETY: the worker is gone and the file is still open for writing.
    let flushed = unsafe { Stream::borrow(writer, |stream| stream.flush()) } == Some(true);
    let mut pin = None;
    if flushed && ticket == lock.read().ticket {
        // SAFETY: the writer still denies writes and deletion. The host
        // verifies that the generated name resolves to this same file.
        let raw = unsafe { fc_pin_written_match(lock.handle.as_ptr(), writer, &item) };
        pin = NonNull::new(raw).map(Pin);
    }
    let eligible = pin.as_mut().is_some_and(|p| p.eligible(&mut item.digest));
    // SAFETY: this closes the writer exactly once, including flush failures.
    if unsafe { fclose(writer) } != 0 || !flushed {
        return -1;
    }
    // Windows may defer the final write time until the writer closes.
    if let Some(pin)=pin && eligible
        // SAFETY: the read pin still owns this file during the final check.
        && unsafe{fc_final_match_identity(pin.0.as_ptr(),lock.read().volume,&mut item)}!=0
    {
        lock.enroll(item);
    }
    0
}

fn retention_candidate(ticket: u64, path: &[u8], bytes: u32) -> Option<(Lock, Owned)> {
    if ticket == 0 {
        return None;
    }
    let item = Owned::candidate(path, bytes)?;
    Some((Lock::open(false).ok()?, item))
}

/// Consume an open details pin. Manual deletion can include incomplete
/// recordings, but a generated match may also need to leave the ledger.
pub(crate) unsafe fn delete(source: &ReplayFile, pin: Handle) -> i32 {
    const FAILED: i32 = 0;
    const DONE: i32 = 1;
    const LEDGER_ERROR: i32 = 2;
    let mut digest = [0; 65];
    let folder = source.folder().map_or(ptr::null(), |name| name.as_ptr());
    // SAFETY: this transfer consumes the pin on failure, or preserves it
    // with an owned directory handle for the matching finish operation.
    let guard = unsafe { fc_prepare_removal(folder, source, pin, digest.as_mut_ptr()) };
    if guard.is_null() {
        return FAILED;
    }
    let mut owner = None;
    let mut approved = true;
    if retention::from_writer(source) {
        match Lock::open(false) {
            Ok(lock) => {
                if let Some(index) = lock.read().index(source) {
                    approved = *lock.read().digest(index) == digest;
                    owner = Some((lock, Some(index)));
                } else {
                    owner = Some((lock, None));
                }
            }
            Err(Problem::Missing) => {}
            Err(Problem::Unavailable) => approved = false,
        }
    }
    let expected = if approved {
        digest.as_ptr()
    } else {
        ptr::null()
    };
    // SAFETY: finish consumes the guard and pin even on cancellation.
    // The ledger remains locked until the result has been recorded.
    if unsafe { fc_finish_removal(guard, pin, source, expected) } == 0 {
        return FAILED;
    }
    if let Some((mut lock, Some(index))) = owner {
        lock.edit().forget(index);
        if !lock.save() {
            return LEDGER_ERROR;
        }
    }
    DONE
}

#[cfg(feature = "module-tests")]
mod fixture {
    use super::*;
    use core::ffi::{CStr, c_char};

    #[unsafe(no_mangle)]
    extern "C" fn fc_retention_start() -> u64 {
        start()
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_retention_limit() -> u32 {
        limit()
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_retention_set(value: u32) -> i32 {
        set_limit(value).into()
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_retention_keep(e: *const Entry) -> i32 {
        // SAFETY: the lab supplies a snapshot or null.
        unsafe { e.as_ref() }.is_some_and(keep).into()
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_retention_tracked(e: *const Entry) -> i32 {
        // SAFETY: the lab supplies a snapshot or null.
        unsafe { e.as_ref() }.map_or(0, tracked)
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_retention_close(
        ticket: u64,
        file: Handle,
        path: *const c_char,
        bytes: u32,
    ) -> i32 {
        // SAFETY: ownership of the live writer and a terminated path.
        unsafe { close(ticket, file, CStr::from_ptr(path).to_bytes(), bytes) }
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_replay_delete(e: *const Entry, pin: Handle) -> i32 {
        // SAFETY: the fixture supplies a snapshot or null, and transfers the pin.
        unsafe {
            if let Some(entry) = e.as_ref() {
                return delete(&entry.source, pin);
            }
            if !pin.is_null() {
                fclose(pin);
            }
            0
        }
    }
}
