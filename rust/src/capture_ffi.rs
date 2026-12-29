//! Signal the disk worker once per published row and once to close.
//! No simulation operation waits on a disk write.
#[cfg(not(feature = "module-tests"))]
pub(crate) mod active;
mod writer;
use crate::capture::{Drain, Queue, SLOTS};
use crate::exclusive::State;
#[cfg(feature = "module-tests")]
use core::ffi::{CStr, c_char};
use core::{ffi::c_void, fmt, ptr::NonNull};

pub(crate) static CAPTURE: Queue<SLOTS> = Queue::new();
struct Signal(NonNull<c_void>);
// SAFETY: SDL permits signaling from any thread. Removing the handle
// exclusively before joining prevents a later producer from waking it.
unsafe impl Send for Signal {}
static READY: State<Option<Signal>> = State::new(None);

impl Signal {
    fn wake(&self) {
        // SAFETY: the host keeps the semaphore alive until the join.
        unsafe { SDL_SignalSemaphore(self.0.as_ptr()) }
    }
}

unsafe extern "C" {
    fn SDL_SignalSemaphore(ready: *mut c_void);
    fn SDL_WaitSemaphore(ready: *mut c_void);
}

fn start(ready: *mut c_void) {
    // The host creates the semaphore before launching the writer and
    // starts producing only after the worker has been launched successfully.
    // A failed semaphore allocation still starts a fresh, empty ledger.
    CAPTURE.begin();
    READY
        .try_with(|out| *out = NonNull::new(ready).map(Signal))
        .unwrap();
}

fn stop() {
    let signal = READY.try_with(Option::take).unwrap();
    CAPTURE.finish();
    if let Some(ready) = signal {
        ready.wake();
    }
}

pub(crate) fn push(kind: u8, fields: fmt::Arguments<'_>) {
    let rejected = READY
        .try_with(|signal| {
            let ready = signal.as_ref()?;
            match CAPTURE.send(kind, fields) {
                Ok(true) => ready.wake(),
                Ok(false) => (),
                Err(row) => return Some(row),
            }
            None
        })
        .unwrap();
    if let Some(row) = rejected {
        crate::console::report(format_args!(
            "recording stopped at row={row} (capacity or disk error)"
        ));
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_capture_row(kind: u8, fields: *const c_char) {
    // SAFETY: tape_row supplies a terminated temporary field string.
    if let Ok(text) = unsafe { CStr::from_ptr(fields) }.to_str() {
        push(kind, format_args!("{text}"));
    } else {
        CAPTURE.fail();
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_capture_fail() {
    CAPTURE.fail()
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_capture_report(length: i32) -> crate::capture::Report {
    CAPTURE.report(length.try_into().ok())
}
