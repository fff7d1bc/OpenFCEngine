//! The desktop opens and closes its FILE. Rust owns the verified samples.
use crate::{
    exclusive::State,
    sound_bank::{Bank, Status, layout},
};
use core::ffi::{c_int, c_void};

static MENU: State<Option<Bank>> = State::new(None);

unsafe extern "C" {
    fn fc_unbuffered_length(file: *mut c_void) -> i64;
    fn fc_read_at(file: *mut c_void, offset: u32, bytes: *mut u8, len: usize) -> c_int;
    fn fc_sample_digest(data: *mut u8, size: u32, actual: *mut u8) -> c_int;
}

/// The desktop supplies a fresh, exclusive stream for the duration of this read.
/// The host's range and hash callbacks retain no buffers.
pub(crate) unsafe fn read(file: *mut c_void) -> Status {
    if MENU.try_with(|slot| *slot = None).is_none() {
        return Status::CheckFailed;
    }
    let bank = Bank::load(
        unsafe { fc_unbuffered_length(file) },
        |offset, out| unsafe { fc_read_at(file, offset, out.as_mut_ptr(), out.len()) != 0 },
        |bytes| {
            let mut actual = [0; 65];
            // SAFETY: hash exactly the assembled ranges into a 64-digit
            // digest and terminator. The host retains neither buffer.
            if unsafe {
                fc_sample_digest(bytes.as_mut_ptr(), bytes.len() as u32, actual.as_mut_ptr())
            } == 0
            {
                Status::CheckFailed
            } else if actual == layout::DIGEST.to_bytes_with_nul() {
                Status::Ready
            } else {
                Status::Mismatch
            }
        },
    );
    let bank = match bank {
        Ok(bank) => bank,
        Err(error) => return error,
    };
    if MENU.try_with(|slot| *slot = Some(bank)).is_none() {
        return Status::CheckFailed;
    }
    Status::Ready
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_read_installed_data(
    file: *mut c_void,
    digest: *mut *const core::ffi::c_char,
) -> Status {
    // SAFETY: the isolated reader supplies a fresh stream and one output slot.
    unsafe {
        *digest = core::ptr::null();
    }
    let status = unsafe { read(file) };
    if status == Status::Ready {
        unsafe {
            *digest = layout::DIGEST.as_ptr();
        }
    }
    status
}

pub fn ready() -> bool {
    MENU.try_with(|bank| bank.is_some()).unwrap_or(false)
}

pub fn sample<T>(id: u32, read: impl FnOnce(&[u8]) -> T) -> Option<T> {
    MENU.try_with(|bank| bank.as_ref()?.sample(id).map(read))
        .flatten()
}

// An independent caller checks the exact bytes delivered for each ID.
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_sound_sample(id: u32, bytes: *mut u8, capacity: usize) -> usize {
    sample(id, |data| {
        if bytes.is_null() || data.len() > capacity {
            return 0;
        }
        // SAFETY: caller provides capacity bytes separate from the bank.
        unsafe { core::ptr::copy_nonoverlapping(data.as_ptr(), bytes, data.len()) };
        data.len()
    })
    .unwrap_or(0)
}
