//! Application lifetime, from the first menu to the last mission. Read or
//! change one piece of session state at a time. Opening a menu, processing
//! an event, or changing the archive can re-enter this module.
use crate::{
    actors::{self, SESSION},
    capture_ffi::active as capture,
    exclusive::State,
    frontend_ffi as frontend,
    input_ffi::{self, session::InputVisit},
    mission::{
        flow,
        phase::{self, PHASE},
    },
    observation::start::PROGRESS,
    profile::progress,
    records::{self, Records},
    render_ffi::wide,
    replay::endpoint::Boundary,
    replay_ffi::reader::visit as tape,
    sdl_ffi,
    session::visits::{End, Visit, Window},
    session_ffi as timing,
    viewer::session as viewer,
};
use core::ffi::CStr;

mod archives;
mod pause;
pub(crate) use archives::{archive, cancel_launch, menu, result, scoreboard};
pub(crate) use pause::pause;

pub(crate) use crate::observation_ffi::events::{assist, bookmark};
pub(crate) use tape::{confirm_launch, map_clock};
pub(crate) fn replay_load() -> bool {
    tape::load() != 0
}

#[derive(Default, Clone, Copy)]
struct Session {
    visit: Visit,
    samples: u32,
    updates: u32,
    window: Window,
    exit: Option<&'static CStr>,
}

static APPLICATION: State<Option<Session>> = State::new(None);
fn change<T>(f: impl FnOnce(&mut Session) -> T) -> T {
    APPLICATION
        .try_with(|app| f(app.get_or_insert_default()))
        .expect("nested session change")
}
fn state() -> Session {
    change(|s| *s)
}

/// Access a record only on the game thread. The loader, menu and live
/// session share the directory from boot through the final sweep.
pub(crate) fn world<T>(f: impl for<'a> FnOnce(Records<'a>) -> T) -> T {
    // SAFETY: these callbacks run synchronously on that thread and expose
    // no references. Records loads the current page on each operation.
    unsafe { records::enter(f) }
}
fn phase() -> u32 {
    world(|r| r.u32(PHASE))
}
fn boundary() -> Boundary {
    state().visit.boundary(phase())
}

pub(crate) fn current() -> InputVisit {
    let Session {
        visit,
        samples,
        updates,
        ..
    } = state();
    InputVisit {
        id: visit.id,
        sample: samples,
        active: visit.active(),
        live: visit.live(),
        leaving: visit.leaving,
        published: visit.published,
        playback: tape::replaying(),
        started: updates != 0,
    }
}

pub(crate) fn mark() {
    change(|s| s.visit.published = true);
}

pub(crate) fn publish() -> bool {
    // Both LAN controls are final now, including on the results board.
    // Closing a window while collecting proposals or waiting for the
    // other player must leave the last committed recording intact.
    if crate::lan_ffi::active() {
        tape::command_input();
    }
    tape::publish();
    !tape::replaying()
}

pub(crate) fn cursor() -> bool {
    state().updates == 0 || phase() != phase::PLAY
}

pub(crate) fn paced() -> bool {
    let v = state().visit;
    !crate::app::probe() && v.live() && !v.leaving && phase() == phase::PLAY
}

pub(crate) fn frame() -> timing::Context {
    let Session {
        visit,
        samples,
        updates,
        ..
    } = state();
    let live = visit.active() && visit.live();
    let playback = tape::replaying();
    timing::Context {
        id: visit.id,
        sample: samples,
        update: updates,
        first: visit.first_update.unwrap_or(0),
        tick: tape::tick(),
        start: crate::app::start(),
        live: live.into(),
        local: (live && !playback && !visit.leaving && phase() == phase::PLAY).into(),
        replay: (playback && tape::running()).into(),
        writer: capture::fc_capture_active().into(),
        watching: viewer::watching().into(),
        probe: crate::app::probe().into(),
        trace: crate::app::tracing().into(),
    }
}

pub(crate) unsafe fn picture(pixels: *const u8, elapsed: u32) {
    // SAFETY: presentation supplies one complete software frame. All three
    // consumers finish using these pixels before returning.
    unsafe {
        if capture::fc_capture_active() {
            if let Some(tick) = tape::picture(pixels, elapsed)
                && tape::replaying()
            {
                crate::app::sample_picture(pixels, tick);
            }
        } else if viewer::watching() {
            viewer::fc_watch_picture(tape::tick(), pixels);
        }
    }
}

pub(crate) fn window_close() {
    if wide::running() {
        return;
    }
    let posted = tape::posted();
    let probe = crate::app::probe();
    let requested = !posted && !probe && input_ffi::closing();
    change(|s| s.window.dispatch(posted, probe, requested));
}

pub(crate) fn request_exit(requested: u32) -> u32 {
    if wide::running() || !change(|s| s.window.take(requested, crate::app::expired())) {
        return requested;
    }
    let reason = tape::window_exit(boundary());
    change(|s| s.exit = Some(reason));
    0
}

pub(crate) fn pump() {
    if !wide::running() {
        tape::post_close(boundary(), false);
    }
}

pub(crate) fn start() {
    if !wide::running() {
        crate::developer_ffi::fc_dev_reset();
        tape::begin();
    }
}

pub(crate) fn seed(live: u32) -> u32 {
    if wide::running() {
        live
    } else {
        tape::seed(crate::lan_ffi::seed(live))
    }
}

pub(crate) fn tick() {
    if !wide::running() {
        tape::timed();
    }
}

pub(crate) fn timed_replay() -> bool {
    !wide::running() && tape::timed_replay()
}

pub(crate) fn sample() -> InputVisit {
    begin_sample(true)
}

/// Count a logical tick even if its LAN command was already captured.
/// Physical edges are consumed once when the command is created.
pub(crate) fn network_sample() {
    begin_sample(false);
}

fn begin_sample(physical: bool) -> InputVisit {
    if wide::running() {
        return InputVisit::default();
    }
    let index = change(|s| {
        s.samples = s.samples.wrapping_add(1);
        s.samples
    });
    timing::fc_timing_input();
    if crate::app::tracing() {
        crate::app::replay(index);
    }
    if physical {
        input_ffi::session::fc_begin_input();
    }
    // Local playback needs its recorded clock before binding the keys.
    // LAN can still pump events and cancel before it commits this tick.
    if !crate::lan_ffi::active() {
        tape::command_input();
    }
    current()
}

/// After the actor update, before contact preparation. Developer commands
/// and recorded observations belong to the same tick.
pub(crate) fn world_update() {
    if wide::running() {
        return;
    }
    input_ffi::session::fc_end_input();
    let now = change(|s| {
        s.updates = s.updates.wrapping_add(1);
        *s
    });
    timing::fc_timing_update(
        now.samples,
        (now.visit.active() && !now.visit.live()).into(),
    );
    let first = archives::update(now.updates);
    crate::developer_ffi::fc_dev_update();
    tape::observe();
    if crate::app::tracing() {
        if now.updates % 8 == 1 {
            archives::audio(c"sample");
        }
        crate::observation_ffi::events::fc_trace_world(now.updates, first.into());
    }
}

pub(crate) fn track_phase() {
    if wide::running() {
        return;
    }
    let current = phase();
    change(|s| {
        if s.visit.active() {
            s.visit.phase = current;
        }
    });
}

pub(crate) fn help(event: u32) {
    if wide::running() || event != 0 {
        return;
    }
    let campaign = archives::mode() == 1;
    frontend::visit::fc_help_requested(campaign.into());
}

pub(crate) fn loading_bar(value: u32) {
    if wide::running() || value != 0 {
        return;
    }
    if world(|r| r.u8(crate::input::window::MENU_ACTIVE) != 0 && r.u32(crate::mainmenu::CARD) != 0)
    {
        // The image and empty track can land in one refresh interval.
        // Present before the loading delay, leaving events for the next poll.
        sdl_ffi::screen::fc_screen_present();
        unsafe extern "C" {
            fn SDL_PumpEvents();
        }
        // SAFETY: this is the SDL thread. All visit borrows have ended.
        unsafe {
            SDL_PumpEvents();
        }
    }
}

pub(crate) fn check_format() {
    if wide::running() {
        return;
    }
    let mode = world(|r| r.u8(crate::render::RGB565));
    crate::log!("renderer 565={mode}");
    if mode == 0 {
        crate::app::fatal(c"unexpected software pixel format");
    }
}

pub(crate) fn shutdown(code: i32) {
    let normal = state().exit.filter(|_| code == 0);
    if normal.is_none() && capture::fc_capture_active() {
        // Keep a failed recording as a prefix without a playable footer.
        crate::capture_ffi::fc_capture_fail();
    }
    archives::close(End::Finish(normal.unwrap_or(c"exit")));
    tape::shutdown();
}

pub(crate) fn updates() -> u32 {
    state().updates
}
