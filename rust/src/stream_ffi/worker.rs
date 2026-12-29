//! One request can be in flight. Semaphores separate file access from
//! collection. The synchronous fallback publishes the same completed batch.
use super::reader::BATCH;
use crate::{exclusive::State, game_files_ffi::archive, worker_ffi};
use core::{ffi::c_void, ptr::NonNull};

type Handle = *mut c_void;
unsafe extern "C" {
    fn SDL_CreateSemaphore(initial: u32) -> Handle;
    fn SDL_DestroySemaphore(semaphore: Handle);
    fn SDL_SignalSemaphore(semaphore: Handle);
    fn SDL_WaitSemaphore(semaphore: Handle);
    fn SDL_WaitSemaphoreTimeout(semaphore: Handle, timeout: i32) -> bool;
}

struct Semaphore(NonNull<c_void>);
impl Semaphore {
    fn new() -> Option<Self> {
        // SAFETY: both directions start empty. A null result owns nothing.
        NonNull::new(unsafe { SDL_CreateSemaphore(0) }).map(Self)
    }
    fn handle(&self) -> Handle {
        self.0.as_ptr()
    }
}
impl Drop for Semaphore {
    fn drop(&mut self) {
        // SAFETY: only a failed launch or a completed join can drop the pair.
        unsafe { SDL_DestroySemaphore(self.handle()) }
    }
}

struct Worker {
    thread: NonNull<c_void>,
    ready: Semaphore,
    complete: Semaphore,
}
// SAFETY: SDL semaphores cross threads. Only the game thread takes and
// joins the sole thread handle before destroying either semaphore.
unsafe impl Send for Worker {}

struct Request {
    offset: u32,
    bytes: u32,
    complete: Handle,
}
// SAFETY: only the semaphore handle crosses threads. The game thread
// keeps it alive until the worker has been joined.
unsafe impl Send for Request {}

static NEXT: State<Option<Request>> = State::new(None);

struct Batch {
    data: &'static mut [u8; BATCH],
    used: usize,
}

// Keep the four-block allocation out of both thread stacks. Move only
// the unique slice and length. No state gate spans a read or a callback.
static BUFFER: State<Option<Batch>> = State::new(Some(Batch {
    data: {
        static mut BYTES: [u8; BATCH] = [0; BATCH];
        let data = &raw mut BYTES;
        // SAFETY: this initializer is the only access to BYTES. Thereafter
        // the reference moves between the mailbox and exactly one owner.
        unsafe { &mut *data }
    },
    used: 0,
}));

fn with_batch(operation: impl FnOnce(&mut Batch)) {
    let mut batch = BUFFER
        .try_with(Option::take)
        .unwrap()
        .expect("archive batch in use");
    operation(&mut batch);
    BUFFER.try_with(|slot| *slot = Some(batch)).unwrap();
}

fn read(offset: u32, bytes: u32) {
    with_batch(|batch| {
        let out = &mut batch.data[..bytes as usize];
        // SAFETY: the destination covers the request. The game thread
        // keeps the stream live until collection, even while closing.
        let actual = unsafe { archive::read(offset, out.as_mut_ptr().cast(), bytes) };
        assert!(actual <= bytes);
        batch.used = actual as usize;
    });
}

unsafe extern "C" fn run(ready: Handle) -> i32 {
    loop {
        // SAFETY: the main thread keeps ready live until this callback returns.
        unsafe { SDL_WaitSemaphore(ready) };
        // A final signal with no queued request terminates the worker.
        let Some(req) = NEXT.try_with(Option::take).unwrap() else {
            return 0;
        };
        read(req.offset, req.bytes);
        // SAFETY: the completion semaphore stays live until join.
        unsafe { SDL_SignalSemaphore(req.complete) };
    }
}
impl Worker {
    fn start() -> Option<Self> {
        let ready = Semaphore::new()?;
        let complete = Semaphore::new()?;
        // SAFETY: stop signals and joins before either semaphore can drop.
        let thread = NonNull::new(unsafe { worker_ffi::start(run, c"archive", ready.handle()) })?;
        Some(Self {
            thread,
            ready,
            complete,
        })
    }
}

struct Reader {
    worker: Option<Worker>,
    pending: bool,
}
static READER: State<Reader> = State::new(Reader {
    worker: None,
    pending: false,
});

pub fn start() {
    if READER
        .try_with(|r| !r.pending && r.worker.is_none())
        .unwrap()
    {
        let worker = Worker::start();
        READER.try_with(|r| r.worker = worker).unwrap();
    }
}

pub fn submit(offset: u32, bytes: u32) {
    let pair = READER
        .try_with(|r| {
            assert!(!r.pending);
            r.pending = true;
            r.worker
                .as_ref()
                .map(|w| (w.ready.handle(), w.complete.handle()))
        })
        .unwrap();
    if let Some((ready, complete)) = pair {
        NEXT.try_with(|slot| {
            *slot = Some(Request {
                offset,
                bytes,
                complete,
            })
        })
        .unwrap();
        // SAFETY: submission publishes the complete request before waking the reader.
        unsafe { SDL_SignalSemaphore(ready) };
    } else {
        read(offset, bytes);
    }
}

/// Negative timeouts drain, zero polls. A timed-out operation still owns
/// its buffer and remains pending for the next poll.
pub fn finish(timeout: i32, consume: impl FnOnce(&[u8])) -> bool {
    let complete = READER
        .try_with(|r| {
            assert!(r.pending);
            r.worker.as_ref().map(|w| w.complete.handle())
        })
        .unwrap();
    if let Some(signal) = complete {
        // SAFETY: only this thread can join or release the worker.
        if timeout < 0 {
            unsafe { SDL_WaitSemaphore(signal) }
        } else if !unsafe { SDL_WaitSemaphoreTimeout(signal, timeout) } {
            return false;
        }
    }
    with_batch(|batch| consume(&batch.data[..batch.used]));
    READER.try_with(|r| r.pending = false).unwrap();
    true
}

pub fn stop() {
    if READER.try_with(|r| r.pending).unwrap() {
        assert!(finish(-1, |_| {}));
    }
    if let Some(worker) = READER.try_with(|r| r.worker.take()).unwrap() {
        // SAFETY: the mailbox is now empty. One final signal lets the
        // worker terminate before either semaphore is destroyed.
        unsafe {
            SDL_SignalSemaphore(worker.ready.handle());
            worker_ffi::join(worker.thread.as_ptr());
        }
    }
}
