//! The producer can stop accepting rows at any time. The worker exclusively
//! uses the file from launch until join. Only a successfully closed stream
//! can be offered for automatic removal.
use super::{CAPTURE, Drain};
use crate::{console::report, replay_names::Stamp, stdio::Text};
use alloc::boxed::Box;
use core::{
    ffi::{CStr, c_char, c_void},
    ptr,
};

type Handle = *mut c_void;
const PATH: usize = 256;

// A thread can start late, even after the final signal. Give it its
// own pair of handles rather than making it look up the active writer.
#[derive(Clone, Copy)]
#[repr(C)]
struct Task {
    ready: Handle,
    stream: Handle,
}

#[repr(C)]
pub struct Writer {
    thread: Handle,
    task: Task,
    ticket: u64,
    path: [u8; PATH],
}

const _: () = assert!(size_of::<Writer>() == 288);

unsafe extern "C" {
    // The host creates an exclusive file without following redirects.
    fn fc_capture_clock(out: *mut Stamp) -> i32;
    fn fc_new_capture(root: *const c_char, relative: *const c_char, leaf: *const c_char) -> Handle;
    fn fc_capture_length(stream: Handle) -> i32;
    fn SDL_CreateSemaphore(initial: u32) -> Handle;
    fn SDL_DestroySemaphore(ready: Handle);
    fn fclose(file: Handle) -> i32;
    #[cfg_attr(all(windows, feature = "module-tests"), link_name = "fc_test_flush")]
    fn fflush(file: Handle) -> i32;
    #[cfg_attr(all(windows, feature = "module-tests"), link_name = "fc_test_puts")]
    fn fputs(row: *const c_char, file: Handle) -> i32;

    #[cfg(all(windows, feature = "module-tests"))]
    fn fc_retention_close(ticket: u64, file: Handle, path: *const c_char, bytes: u32) -> i32;
}

unsafe extern "C" fn drain(context: Handle) -> i32 {
    // SAFETY: the launcher hands this copy to exactly one thread. Take
    // ownership immediately so the file owner can move during a slow start.
    let task = *unsafe { Box::from_raw(context.cast::<Task>()) };
    loop {
        // SAFETY: every published slot signals this semaphore. A final
        // signal wakes an idle writer for the close transition.
        unsafe { super::SDL_WaitSemaphore(task.ready) };
        let result = CAPTURE.consume(|row, flush| {
            // SAFETY: queue publication requires a complete terminated
            // line. No other thread accesses the file during the write.
            unsafe {
                fputs(row.as_ptr().cast(), task.stream) >= 0 && (!flush || fflush(task.stream) == 0)
            }
        });
        match result {
            Drain::Empty | Drain::Written => (),
            Drain::Failed => return 1,
            Drain::Done => return 0,
        }
    }
}

impl Writer {
    fn path(&self) -> &str {
        CStr::from_bytes_until_nul(&self.path)
            .ok()
            .and_then(|path| path.to_str().ok())
            .unwrap_or("?")
    }
    fn finish(&mut self, mut io_error: bool) -> bool {
        // SAFETY: called only after the join or a worker startup failure.
        // Query the live handle if flushing lost a buffered batch. The
        // path could already refer to a different file.
        let stream = self.task.stream;
        let length = unsafe {
            if !self.task.ready.is_null() {
                SDL_DestroySemaphore(self.task.ready)
            }
            io_error |= fflush(stream) != 0;
            if io_error {
                let bytes = fc_capture_length(stream);
                let length = u32::try_from(bytes)
                    .ok()
                    .filter(|&n| n <= crate::replay::MAX_FILE as u32);
                if length.is_none() {
                    report(format_args!(
                        "recording size unavailable, reporting queued rows and bytes"
                    ));
                }
                length
            } else {
                None
            }
        };
        let summary = CAPTURE.report(length);
        let mut failed = io_error || self.thread.is_null() || summary.failed != 0;
        // SAFETY: both paths close the handle exactly once. Only the
        // successful Windows path registers the final length for retention.
        let status = unsafe {
            #[cfg(windows)]
            if self.ticket != 0 && !failed {
                #[cfg(feature = "module-tests")]
                {
                    fc_retention_close(
                        self.ticket,
                        stream,
                        self.path.as_ptr().cast(),
                        summary.bytes,
                    )
                }
                #[cfg(not(feature = "module-tests"))]
                {
                    crate::retention_ffi::close(
                        self.ticket,
                        stream,
                        self.path().as_bytes(),
                        summary.bytes,
                    )
                }
            } else {
                fclose(stream)
            }
            #[cfg(not(windows))]
            fclose(stream)
        };
        failed |= status != 0;
        report(format_args!(
            "recording closed file={} rows={} bytes={} failed={}",
            self.path(),
            summary.rows,
            summary.bytes,
            i32::from(failed)
        ));
        self.thread = ptr::null_mut();
        self.task = Task {
            ready: ptr::null_mut(),
            stream: ptr::null_mut(),
        };
        self.ticket = 0;
        !failed
    }
}

#[cfg(not(feature = "module-tests"))]
impl Writer {
    pub(super) fn start(visit: u32, retain: bool) -> Option<Self> {
        use crate::replay::catalogue::CURRENT;
        let mut slot = Self {
            thread: ptr::null_mut(),
            task: Task {
                ready: ptr::null_mut(),
                stream: ptr::null_mut(),
            },
            ticket: 0,
            path: [0; PATH],
        };
        if !slot.open(CURRENT, visit) {
            return None;
        }
        #[cfg(windows)]
        if retain {
            slot.ticket = crate::retention_ffi::start();
        }
        #[cfg(not(windows))]
        let _ = retain;
        Some(slot)
    }

    pub(super) fn file_name(&self) -> [u8; PATH] {
        self.path
    }

    pub(super) fn join(mut self) -> bool {
        self.close()
    }
}

fn create(root: &CStr, visit: u32, path: &mut [u8; PATH]) -> Handle {
    let mut stamp = Stamp::default();
    // SAFETY: the host writes eight UTC and process fields.
    if unsafe { fc_capture_clock(&mut stamp) } == 0 {
        return ptr::null_mut();
    }
    // Preserve native bytes in the selected directory. Only the generated
    // leaf is ASCII. Leave one byte for the slash and one for the null.
    let mut relative = [0; PATH];
    let start = root.to_bytes().len();
    if start > PATH - 2 {
        return ptr::null_mut();
    }
    relative[..start].copy_from_slice(root.to_bytes());
    relative[start] = b'/';
    if stamp
        .recording(visit, Text(&mut relative[start + 1..]))
        .is_err()
    {
        return ptr::null_mut();
    }
    *path = relative;
    // SAFETY: each spelling is terminated and lives through this call.
    unsafe {
        fc_new_capture(
            root.as_ptr(),
            path.as_ptr().cast(),
            path[start + 1..].as_ptr().cast(),
        )
    }
}

impl Writer {
    fn open(&mut self, root: &CStr, visit: u32) -> bool {
        if !self.task.stream.is_null() {
            return false;
        }
        self.ticket = 0;
        let stream = create(root, visit, &mut self.path);
        if stream.is_null() {
            return false;
        }
        // SAFETY: start with an empty signal owned by this writer.
        let ready = unsafe { SDL_CreateSemaphore(0) };
        self.task = Task { ready, stream };
        super::start(ready);
        if !ready.is_null() {
            let argument = Box::into_raw(Box::new(self.task));
            // SAFETY: the worker owns this copy on success. Its file and
            // signal remain live until close joins the worker.
            self.thread = unsafe { crate::worker_ffi::start(drain, c"capture", argument.cast()) };
            if self.thread.is_null() {
                // SAFETY: no thread started, so ownership remains here.
                unsafe { drop(Box::from_raw(argument)) };
            }
        }
        if self.thread.is_null() {
            super::stop();
            self.finish(false);
            return false;
        }
        report(format_args!("recording file={}", self.path()));
        true
    }

    fn close(&mut self) -> bool {
        if self.thread.is_null() {
            return true;
        }
        super::stop();
        // SAFETY: this writer owns the only join handle. The worker
        // has its own task and never accesses this writer.
        let status = unsafe { crate::worker_ffi::join(self.thread) };
        self.finish(status != 0)
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_open_recorder(
    writer: *mut Writer,
    root: *const c_char,
    visit: u32,
) -> bool {
    // SAFETY: the fixture supplies initialized, exclusive storage and
    // a separate terminated directory string through this call.
    unsafe { (*writer).open(CStr::from_ptr(root), visit) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_close_recorder(writer: *mut Writer) -> bool {
    // SAFETY: the fixture is the sole owner of this initialized slot.
    unsafe { (*writer).close() }
}
