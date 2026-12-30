//! One value describes the session at a poll or immediately after the
//! recorded command and keyboard sample. It is never kept across frames.
use crate::{
    exclusive::State,
    input::session::{self, Mode, PollClock, Sample, Session, Visit},
    records::{Records, enter},
    render_ffi::wide,
};

use super::{edges, focus, pad};
use crate::mission::phase::{PHASE, PLAY};

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub(crate) struct InputVisit {
    pub id: u32,
    pub sample: u32,
    pub active: bool,
    pub live: bool,
    pub leaving: bool,
    pub published: bool,
    pub playback: bool,
    pub started: bool,
}
const _: () = assert!(size_of::<InputVisit>() == 16);

impl InputVisit {
    pub(crate) fn cursor(self, r: Records<'_>) -> bool {
        !self.started || r.u32(PHASE) != PLAY
    }
    pub(crate) fn live_play(self) -> bool {
        // SAFETY: active visits own live game records on this thread.
        self.active && self.live && unsafe { enter(|r| r.u32(PHASE) == PLAY) }
    }
    pub(crate) fn local_play(self) -> bool {
        !self.playback && !self.leaving && self.live_play()
    }
    pub(crate) fn read(self, r: Records<'_>) -> Visit {
        Visit {
            active: self.active,       // Includes loading.
            live: self.live,           // World updates have begun.
            leaving: self.leaving,     // No new local controls during teardown.
            published: self.published, // First controller publication has run.
            playback: self.playback,   // Replay owns both action words.
            cursor: self.cursor(r),
            direct: pad::direct(), // Merge actions instead of simulating key events.
        }
    }
}

pub(crate) fn current() -> InputVisit {
    // SAFETY: the owner returns a copy and runs no callbacks.
    crate::lifecycle::current()
}

#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_frontend_setup() -> i32;
    fn fc_test_input_library();
    fn fc_test_input_clock() -> u32;
    fn fc_test_input_poll(mode: i32);
    fn fc_test_first_input();
}
unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_scene_compare_arm(enable: i32);
}

static POLL: State<PollClock> = State::new(PollClock::new());
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_poll_input() {
    focus::release();
    if !current().playback {
        #[cfg(not(feature = "module-tests"))]
        crate::browser::fc_watch_library_poll();
        #[cfg(feature = "module-tests")]
        // SAFETY: the host fixture observes menu polling.
        unsafe {
            fc_test_input_library()
        }
    }
    if !pad::enabled() {
        return;
    }
    #[cfg(not(feature = "module-tests"))]
    let now = crate::sdl_ffi::ticks() as u32;
    #[cfg(feature = "module-tests")]
    // SAFETY: the host fixture owns the millisecond clock.
    let now = unsafe { fc_test_input_clock() };
    if !POLL
        .try_with(|clock| clock.due(now))
        .expect("nested input clock")
    {
        return;
    }
    // SAFETY: the synchronous menu visit may have changed the session.
    // Read it after returning, before asking which controls to publish.
    let mode = unsafe {
        enter(|r| {
            current().read(r).mode(r, || {
                #[cfg(feature = "module-tests")]
                {
                    fc_frontend_setup() != 0
                }
                #[cfg(not(feature = "module-tests"))]
                {
                    crate::mainmenu_ffi::setup(r)
                }
            })
        })
    };
    #[cfg(not(feature = "module-tests"))]
    pad::pump(mode);
    #[cfg(feature = "module-tests")]
    // SAFETY: the host observes the mode, then pumps the real controller.
    unsafe {
        fc_test_input_poll(mode as i32)
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_begin_input() {
    focus::release();
    let visit = current();
    edges::begin(visit.live_play(), visit.id, visit.sample);
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_end_input() {
    edges::end()
}

struct Host;

impl Session for Host {
    fn actions(&self, sample: Sample) -> u32 {
        let mode = match sample {
            Sample::First { poll } => {
                // SAFETY: mark before a possible device poll and its callbacks.
                crate::lifecycle::mark();
                if poll {
                    #[cfg(not(feature = "module-tests"))]
                    pad::begin_play();
                    #[cfg(feature = "module-tests")]
                    // SAFETY: the fixture records the edge then begins real play.
                    unsafe {
                        fc_test_first_input()
                    }
                }
                Mode::Play
            }
            Sample::Play => Mode::Play,
            Sample::Results => Mode::Results,
        };
        pad::actions(Some(mode))
    }
    fn record(&self) -> bool {
        // SAFETY: both words are published before the recording observes them.
        crate::lifecycle::publish()
    }
    fn arm_camera(&self, enable: bool) {
        // SAFETY: this updates capture policy on the same thread.
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_scene_compare_arm(enable.into())
        }
        #[cfg(not(feature = "module-tests"))]
        crate::render_ffi::presentation::arm(enable)
    }
}

pub(crate) fn collect(r: Records<'_>, visit: Visit) {
    if !wide::running() {
        session::collect(r, visit, &Host);
        if visit.results(r) && super::with(|d| d.results.as_mut().is_some_and(|b| b.merge(r))) {
            crate::panel_ffi::click();
        }
    }
}

/// Read a new LAN play command after pumping the window. A quick Escape
/// belongs to this command even if several are read before a world update.
#[cfg(not(feature = "module-tests"))]
pub(crate) fn local_word(r: Records<'_>) -> u32 {
    session::local_word(r, current().read(r), &Host, || {
        fc_begin_input();
        let word = super::with(|d| crate::input::keyboard::word(r, 0, |key| d.held(key)));
        fc_end_input();
        word
    })
}

pub(crate) fn publish(r: Records<'_>) {
    if !wide::running() {
        session::record(r, &Host);
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn probe_publish_input(visit: InputVisit) {
    // SAFETY: the SDL fixture supplies the same record pages as the player.
    unsafe {
        enter(|r| {
            collect(r, visit.read(r));
            publish(r);
        })
    }
}
