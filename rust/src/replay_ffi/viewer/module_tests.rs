//! The private panel caller operates a synthetic child. Check both memory
//! layouts before letting C inspect the pending control and cache changes.
//! Return a stop request to C before its simulated exit jumps back to a test.
use super::{
    Details, Edits, Playback, Point, Request, Speed,
    local::Local,
    process::{self, Session},
    session,
};
use crate::{
    replay::transport::{AfterSeek, Destination, Pacing},
    sdl_ffi::events::Event,
};
use core::ptr;

#[repr(C)]
pub(super) struct Controls {
    pub(super) elapsed: u64,
    target_time: u64,
    next_preview: u64,
    deadline: u64,
    target: u32,
    selected: u32,
    tick: u32,
    pub(super) armed: u32,
    rate: u32,
    pause: bool,
    mark: bool,
    cancel: bool,
    omitted: bool,
    inspecting: bool,
    comparing: bool,
    rewinding: bool,
}

impl Controls {
    pub(super) const EMPTY: Self = Self {
        elapsed: 0,
        target_time: 0,
        next_preview: 0,
        deadline: 0,
        target: 0,
        selected: 0,
        tick: 0,
        armed: 0,
        rate: Speed::Normal as u32,
        pause: false,
        mark: false,
        cancel: false,
        omitted: false,
        inspecting: false,
        comparing: false,
        rewinding: false,
    };

    pub(super) fn read(&self) -> Playback {
        let after = if self.comparing {
            AfterSeek::Compare {
                inspect: self.inspecting,
            }
        } else if self.inspecting {
            AfterSeek::Inspect
        } else {
            AfterSeek::Pause
        };
        Playback {
            head: Point {
                tick: self.tick,
                elapsed: self.elapsed,
            },
            speed: Speed::from_index(self.rate).unwrap_or_default(),
            destination: Destination {
                point: Point {
                    tick: self.target,
                    elapsed: self.target_time,
                },
                bookmark: self.selected,
                after,
                restarted: self.rewinding,
            },
            pause: self.pause,
            mark: self.mark,
            cancel: self.cancel,
            omitted: self.omitted,
            armed_tick: self.armed,
            next_preview: self.next_preview,
            pacing: Pacing::from_deadline(self.deadline),
        }
    }

    pub(super) fn write(&mut self, p: Playback) {
        let d = p.destination;
        self.target = d.point.tick;
        self.target_time = d.point.elapsed;
        self.selected = d.bookmark;
        self.rate = p.speed as u32;
        self.rewinding = d.restarted;
        self.inspecting = d.after.inspect();
        self.comparing = d.after.compare();
        self.elapsed = p.head.elapsed;
        self.tick = p.head.tick;
        self.armed = p.armed_tick;
        self.pause = p.pause;
        self.mark = p.mark;
        self.cancel = p.cancel;
        self.omitted = p.omitted;
        self.next_preview = p.next_preview;
        self.deadline = p.pacing.deadline();
    }
}

#[unsafe(no_mangle)]
extern "C" fn fc_review_accept(
    request: &Request,
    details: &Details,
    activate: Option<&mut Controls>,
) -> i32 {
    let Some((speed, seek)) = request.decode(details) else {
        return 0;
    };
    if let Some(state) = activate {
        let mut p = state.read();
        p.speed = speed;
        p.destination = seek;
        state.write(p);
    }
    1
}

// The C fixture edits a synthetic child between operations. It needs to
// see the numeric representation, including legacy values at handoff.
#[repr(C)]
struct Child {
    session: *mut Session,
    local: Local,
}
static mut CHILD: Child = Child {
    session: ptr::null_mut(),
    local: Local::NEW,
};

pub(super) fn current() -> *mut Session {
    // SAFETY: the fixture is single-threaded, including synthetic input.
    unsafe { CHILD.session }
}
pub(super) fn install(p: *mut Session) {
    // SAFETY: startup precedes any playback or event dispatch.
    unsafe { CHILD.session = p }
}
pub(super) fn with<T>(f: impl FnOnce(&mut Local) -> T) -> T {
    // SAFETY: the fixture never borrows a local field over a host call.
    let p = &raw mut CHILD;
    unsafe { f(&mut (*p).local) }
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_review_child(mapping: usize, local: usize) -> *mut Child {
    assert_eq!(mapping, size_of::<Session>());
    assert_eq!(local, size_of::<Child>());
    &raw mut CHILD
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_watch_poll(tick: u32) -> i32 {
    session::poll(tick).into()
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_watch_step(tick: u32, delta: u32) -> i32 {
    session::step(tick, delta).into()
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_watch_picture(tick: u32, pixels: *const u8) -> i32 {
    unsafe { session::picture(tick, pixels) }.into()
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_watch_pause(tick: u32, reached: i32) -> i32 {
    session::pause(tick, reached != 0).into()
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_watch_discard() {
    session::discard()
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_watch_take(view: &mut Session) {
    session::take_destination(&mut view.payload)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_watch_input(event: *const Event) -> i32 {
    unsafe { session::input(event) }
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_watch_result(view: &Session, failed: i32, edits: &mut Edits) -> i32 {
    process::collect(view, failed != 0, edits)
}
