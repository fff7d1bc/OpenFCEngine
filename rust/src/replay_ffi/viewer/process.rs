//! The browser and its child use the same mapping, never the same live
//! controls. Between launch and a confirmed exit the browser may write
//! only the cancellation flag.
use super::{Details, Edits, children, playback::Shared, session};
use crate::{
    console,
    input::controller::Mode,
    input_ffi::pad,
    replay::{MARKS, catalogue::Entry},
    sdl_ffi::{
        events::{CLOSE, Event, QUIT},
        window,
    },
    stock,
};
use core::{
    ffi::{CStr, c_char, c_void},
    ptr::NonNull,
    sync::atomic::{AtomicI32, Ordering},
};

pub(super) const FAILED: i32 = 0;
pub(super) const MISSING: i32 = 1;
pub(super) const INCOMPATIBLE: i32 = 2;
pub(super) const STOPPED: i32 = 3;
pub(super) const ENDED: i32 = 4;
pub(super) const NO_PICTURE: i32 = 5;
const SIGNATURE: u32 = 0x46565734; // FVW4 groups the selected file metadata.

#[repr(C)]
pub(super) struct Session {
    signature: u32,
    owner_id: u32,
    cancel: AtomicI32,
    pub result: AtomicI32,
    pub entry: Entry,
    pub payload: Shared,
}
const BYTES: usize = size_of::<Session>();

unsafe extern "C" {
    fn fc_review_create(bytes: usize, channel: *mut usize, owner: *mut u32) -> *mut Session;
    fn fc_review_unmap(view: *mut Session, bytes: usize);
    fn fc_review_close(channel: usize);
    fn fc_review_receive(token: *const c_char, bytes: usize) -> *mut Session;
    fn fc_review_attach(owner: u32) -> i32;
    fn fc_review_detach();
    fn fc_review_gone(owner: u32) -> i32;
    fn fc_review_start(channel: usize, id: *mut u32) -> usize;
    fn fc_review_wait_child(process: usize, code: *mut u32) -> i32;
    #[cfg(feature = "module-tests")]
    fn fc_replay_open(entry: *const Entry) -> *mut c_void;
    fn SDL_HideWindow(window: *mut c_void) -> bool;
    fn SDL_ShowWindow(window: *mut c_void) -> bool;
    fn SDL_RaiseWindow(window: *mut c_void) -> bool;
}

struct Mapping {
    view: NonNull<Session>,
    channel: usize,
}
impl Drop for Mapping {
    fn drop(&mut self) {
        // SAFETY: this process owns one view. Only the browser retains
        // the extra handle needed to pass it to the next child.
        unsafe {
            fc_review_unmap(self.view.as_ptr(), BYTES);
            if self.channel != 0 {
                fc_review_close(self.channel);
            }
        }
    }
}

impl Mapping {
    fn create() -> Option<Self> {
        let (mut channel, mut id) = (0, 0);
        // SAFETY: the OS supplies zeroed, page-aligned shared storage.
        let view = NonNull::new(unsafe { fc_review_create(BYTES, &mut channel, &mut id) })?;
        unsafe {
            (*view.as_ptr()).signature = SIGNATURE;
            (*view.as_ptr()).owner_id = id;
        }
        Some(Self { view, channel })
    }

    fn poll(&self) {
        // SAFETY: the cancel word is separate from all published payload
        // fields. Its address stays fixed while either process is active.
        let cancel = unsafe { &(*self.view.as_ptr()).cancel };
        while let Some(event) = Event::poll() {
            if window::owns(&event)
                && matches!(event.kind(), QUIT | CLOSE)
                && cancel.swap(1, Ordering::SeqCst) == 0
            {
                #[cfg(not(feature = "module-tests"))]
                crate::input_ffi::fc_post_close();
                #[cfg(feature = "module-tests")]
                unsafe {
                    unsafe extern "C" {
                        fn fc_post_close();
                    }
                    fc_post_close();
                }
            }
        }
        if session::closing() {
            cancel.store(1, Ordering::SeqCst);
        }
    }

    fn run(&self, entry: &Entry, seek: u32, edits: &mut Edits) -> i32 {
        let view = self.view.as_ptr();
        // SAFETY: no child can access this visit before startup.
        unsafe {
            (*view).entry = *entry;
            (*view).result.store(FAILED, Ordering::SeqCst);
        }
        let mut id = 0;
        // SAFETY: the new process receives only the mapping handle. No
        // file name, mission or recording text enters its command line.
        let child = unsafe { fc_review_start(self.channel, &mut id) };
        if child == 0 {
            #[cfg(windows)]
            console::report(format_args!("viewer launch failed error={id}"));
            return FAILED;
        }
        #[cfg(windows)]
        {
            let archive = CStr::from_bytes_until_nul(&entry.archive)
                .unwrap()
                .to_string_lossy();
            console::report(format_args!(
                "viewer started pid={id} archive={archive} target={seek}"
            ));
        }
        #[cfg(not(windows))]
        let _ = seek;
        let mut code = 0;
        let status = loop {
            // SAFETY: this is the only waiter. A nonzero result releases
            // the OS process handle, even if it cannot confirm the exit.
            match unsafe { fc_review_wait_child(child, &mut code) } {
                0 => {
                    self.poll();
                    #[cfg(not(windows))]
                    crate::sdl_ffi::delay(20);
                }
                1 => {
                    // SAFETY: the child exited. Only now read its result.
                    break collect(unsafe { &*view }, code != 0, edits);
                }
                _ => break FAILED,
            }
        };
        #[cfg(not(windows))]
        let code = code as i32;
        console::report(format_args!(
            "viewer returned exit={code} result={status} marks={}",
            edits.count
        ));
        // SAFETY: STOPPED requires a confirmed exit. Check the browser's
        // event queue again before honoring a request for another child.
        if status == STOPPED && unsafe { (*view).payload.request.back } != 0 {
            self.poll();
            unsafe {
                if (*view).cancel.load(Ordering::SeqCst) != 0 || session::closing() {
                    (*view).payload.request.back = 0;
                }
            }
        }
        status
    }
}

pub(super) fn collect(session: &Session, failed: bool, edits: &mut Edits) -> i32 {
    let status = session.result.load(Ordering::SeqCst);
    if !edits.collect(&session.payload.edits)
        || (failed && !matches!(status, MISSING | INCOMPATIBLE))
    {
        return FAILED;
    }
    status
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_watch_launch"))]
pub(crate) extern "C" fn launch(
    entry: &Entry,
    details: &Details,
    selected: u32,
    edits: &mut Edits,
) -> i32 {
    edits.count = 0;
    edits.drift = 0;
    let Ok(name) = CStr::from_bytes_until_nul(&entry.archive) else {
        return FAILED;
    };
    if name
        .to_bytes()
        .eq_ignore_ascii_case(stock::archive(true, 0, true).unwrap().to_bytes())
    {
        return INCOMPATIBLE;
    }
    let window = window::current();
    if window.is_null()
        || session::watching()
        || selected > details.count
        || details.count as usize > MARKS
    {
        return FAILED;
    }
    let Some(mapping) = Mapping::create() else {
        return FAILED;
    };
    // SAFETY: the window and mixer belong to the browser. Hide only that
    // window, restore it after the last seek, then release the channel.
    let mixer = unsafe { super::playback::fc_watch_hold_audio(1) } != 0;
    pad::pump(Mode::Off);
    unsafe { SDL_HideWindow(window) };
    let status = unsafe {
        children::run(
            &raw mut (*mapping.view.as_ptr()).payload,
            details,
            selected,
            edits,
            |seek, marks| mapping.run(entry, seek, marks),
        )
    };
    unsafe {
        SDL_ShowWindow(window);
        SDL_RaiseWindow(window);
        if mixer {
            super::playback::fc_watch_hold_audio(0);
        }
    }
    pad::pump(Mode::Off);
    status
}

/// The child pins the mapping until process exit, including through
/// shutdown callbacks. Failed opens release it before the caller returns.
pub(super) unsafe fn receive(token: *const c_char) -> Option<(NonNull<Session>, NonNull<c_void>)> {
    // SAFETY: native validation checks token spelling and maps exactly
    // BYTES. Shared fields contain only integer and fixed-array data.
    let view = NonNull::new(unsafe { fc_review_receive(token, BYTES) })?;
    let mapping = Mapping { view, channel: 0 };
    let s = unsafe { view.as_ref() };
    let p = &s.payload;
    if s.signature != SIGNATURE
        || p.edits.count != 0
        || p.request.prior > p.details.count
        || p.details.count as usize > MARKS
        || p.details.count > p.details.total
        || p.request.decode(&p.details).is_none()
        || s.entry.source.file[0] == 0
        || s.entry.source.file.last() != Some(&0)
        || s.entry.archive.last() != Some(&0)
        || s.entry.sha.last() != Some(&0)
    {
        return None;
    }
    // SAFETY: the native parent check completes before reopening any data.
    if unsafe { fc_review_attach(s.owner_id) } == 0 {
        return None;
    }
    #[cfg(not(feature = "module-tests"))]
    let file = crate::replay_ffi::library::playable(&s.entry);
    #[cfg(feature = "module-tests")]
    // SAFETY: the desktop fixture supplies a pinned test stream.
    let file = NonNull::new(unsafe { fc_replay_open(&s.entry) });
    let Some(file) = file else {
        unsafe { fc_review_detach() };
        return None;
    };
    core::mem::forget(mapping);
    Some((view, file))
}

pub(super) unsafe fn owner_closed(view: *mut Session) -> bool {
    // SAFETY: cancellation may change during playback. The owner ID is
    // immutable and the native process handle stays open for this visit.
    unsafe { (*view).cancel.load(Ordering::SeqCst) != 0 || fc_review_gone((*view).owner_id) != 0 }
}
