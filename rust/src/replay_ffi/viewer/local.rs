//! The child owns one set of transport controls and one picture cache.
//! Input can arrive while a host operation is in progress. Do not retain
//! a borrow of local state across presentation, the mixer, or a panel.
#[cfg(not(feature = "module-tests"))]
use super::process::Session;
use super::{History, Playback, Point, Timeline, cache::Cache};
use crate::replay::TRACK;

#[cfg(feature = "module-tests")]
pub(super) use super::module_tests::{current, install, with};

#[cfg(not(feature = "module-tests"))]
use core::sync::atomic::{AtomicPtr, Ordering};

#[cfg(not(feature = "module-tests"))]
static SESSION: AtomicPtr<Session> = AtomicPtr::new(core::ptr::null_mut());

#[cfg(not(feature = "module-tests"))]
pub(super) fn current() -> *mut Session {
    SESSION.load(Ordering::Acquire)
}

#[cfg(not(feature = "module-tests"))]
pub(super) fn install(p: *mut Session) {
    // The pinned mapping survives through process shutdown. Other threads
    // (notably the mixer) only need to know whether a viewer is present.
    SESSION.store(p, Ordering::Release);
}

#[cfg(not(feature = "module-tests"))]
pub(super) fn with<T>(f: impl FnOnce(&mut Local) -> T) -> T {
    static LOCAL: crate::exclusive::State<Local> = crate::exclusive::State::new(Local::NEW);
    LOCAL.try_with(f).expect("nested viewer state access")
}

const ZERO: Point = Point {
    tick: 0,
    elapsed: 0,
};
pub(super) const EMPTY: Timeline = Timeline {
    point: [ZERO; TRACK + 1],
    last: ZERO,
    duration: 0,
    ticks: 0,
    next: 0,
};

#[cfg_attr(feature = "module-tests", repr(C))]
pub(super) struct Local {
    #[cfg(not(feature = "module-tests"))]
    control: Option<Playback>,
    #[cfg(feature = "module-tests")]
    control: super::module_tests::Controls,
    pub history: History,
    pub recent: Cache,
    pub index: Timeline,
    pub stopping: bool,
    pub finished: bool,
    pub started: bool,
    pub active: bool,
}

impl Local {
    pub(super) const NEW: Self = Self {
        #[cfg(not(feature = "module-tests"))]
        control: None,
        #[cfg(feature = "module-tests")]
        control: super::module_tests::Controls::EMPTY,
        history: History::new(),
        recent: Cache::new(),
        index: EMPTY,
        stopping: false,
        finished: false,
        started: false,
        active: false,
    };

    pub(super) fn read(&self) -> Playback {
        #[cfg(not(feature = "module-tests"))]
        return self.control.unwrap_or_default();
        #[cfg(feature = "module-tests")]
        self.control.read()
    }

    pub(super) fn change<T>(&mut self, f: impl FnOnce(&mut Playback) -> T) -> T {
        #[cfg(not(feature = "module-tests"))]
        return f(self.control.get_or_insert_with(Playback::default));
        #[cfg(feature = "module-tests")]
        {
            let mut p = self.control.read();
            let result = f(&mut p);
            self.control.write(p);
            result
        }
    }
}

pub(super) fn control() -> Playback {
    with(|s| s.read())
}

pub(super) fn change<T>(f: impl FnOnce(&mut Playback) -> T) -> T {
    with(|s| s.change(f))
}

/// Detach the single owner before asking the renderer for a picture.
/// Nested input never reaches an alias of the live frame buffers.
pub(super) fn cache<T>(f: impl FnOnce(&mut Cache) -> T) -> T {
    let mut owned = with(|s| core::mem::replace(&mut s.recent, Cache::new()));
    let result = f(&mut owned);
    with(|s| s.recent = owned);
    result
}

pub(super) struct Index;

impl super::Positions for Index {
    fn latest(&self) -> u32 {
        with(|s| s.history.latest())
    }
    fn previous(&self) -> u32 {
        with(|s| s.history.previous())
    }
    fn back(&self, at: Point) -> Point {
        with(|s| s.history.back(at))
    }
    fn seek(&self, index: usize) -> Option<Point> {
        with(|s| s.index.point.get(index).copied())
    }
}
