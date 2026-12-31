//! One game-thread observer from input sample to SDL present. Each access
//! ends before gameplay, a panel, the recorder or a renderer can call back.
use crate::{
    exclusive::State,
    lifecycle::frame as context,
    mainmenu_ffi,
    mission::{
        flow::frame::SERIAL,
        phase::{PHASE, PLAY, SPLIT},
    },
    records::{Records, enter},
    render::software::{BACK_BITS, BACK_PITCH, submit::CAMERA_INDEX},
    render_ffi::{presentation as scene, wide},
    sdl_ffi::{
        self,
        video::{SDL_GetWindowFlags, SDL_RenderPresent},
        window::current,
    },
    session::{Frames, output::Submission},
};
use core::ffi::c_void;

#[derive(Clone, Copy)]
pub(crate) struct Context {
    pub(crate) id: u32,
    pub(crate) sample: u32,
    pub(crate) update: u32,
    pub(crate) first: u32,
    pub(crate) tick: u32,
    pub(crate) start: u32,
    pub(crate) live: bool,
    pub(crate) local: bool,
    pub(crate) replay: bool,
    pub(crate) writer: bool,
    pub(crate) watching: bool,
    pub(crate) probe: bool,
    pub(crate) trace: bool,
}

fn records<T>(read: impl for<'a> FnOnce(Records<'a>) -> T) -> T {
    // SAFETY: all these callbacks run within the live game-thread context.
    unsafe { enter(read) }
}
static FRAMES: State<Option<Frames>> = State::new(None);
fn frame<T>(action: impl FnOnce(&mut Frames) -> T) -> T {
    FRAMES
        .try_with(|f| action(f.get_or_insert_with(Frames::default)))
        .expect("overlap in game picture accounting")
}

static ORIGIN: State<Option<(u64, u64)>> = State::new(None);
fn micros() -> u32 {
    let (begin, hz) = ORIGIN
        .try_with(|origin| *origin.get_or_insert_with(sdl_ffi::clock))
        .expect("overlapping frame clocks");
    let ticks = sdl_ffi::counter().wrapping_sub(begin);
    (ticks.wrapping_mul(1_000_000) / hz) as u32
}

pub(crate) fn input() {
    let us = micros();
    frame(|f| f.sample(us));
}
pub(crate) fn update(sample: u32, first: bool) {
    let us = micros();
    frame(|f| f.step(sample, us, first));
}
pub(crate) fn pause() {
    frame(|f| f.visit.timing.pause());
}

pub(crate) struct Totals {
    pub(crate) submitted: u32,
    pub(crate) slowest: u32,
}

pub(crate) fn end_visit(id: u32) -> Totals {
    let v = frame(|f| core::mem::take(&mut f.visit));
    v.timing.report(id);
    v.output.report(id);
    Totals {
        submitted: v.timing.submitted,
        slowest: v.timing.slowest,
    }
}

fn report(c: Context) {
    if !c.probe {
        crate::clock_ffi::report_waits();
    }
    let (ticks, rendered) = frame(|f| (f.ticks, f.rendered));
    crate::log!(
        "stats ticks={ticks} rendered={rendered} updates={} samples={}",
        c.update,
        c.sample
    );
}

pub(crate) fn summary() {
    report(context());
}

pub(crate) fn draw(head: u32) {
    if wide::running() {
        return;
    }
    let us = micros();
    let c = context();
    let trace = c.trace.then_some(if c.live { c.id } else { 0 });
    frame(|f| f.draw(us, c.update, trace));
    // Bookmarks count published inputs even when the map stops the world.
    scene::frame::draw(head, if c.replay { c.tick } else { c.update });
    let us = micros();
    frame(|f| f.stages.scene = us);
}

pub(crate) fn map(active: bool) {
    use crate::render::wide::{PilotView, pilot_view};
    // Both maps still consume actions. Only the displayed one can set
    // the local caption and the refresh policy for this image.
    if wide::running() || records(|r| pilot_view(r) == PilotView::Hidden) {
        return;
    }
    if active {
        frame(|f| f.refresh.tactical = true);
    }
    scene::map(active);
}

pub(crate) fn unlock() {
    if wide::running() || !frame(|f| f.pending) {
        return;
    }
    let us = micros();
    frame(|f| f.stages.unlock = us);
    records(|r| {
        let back = r.u32(BACK_BITS);
        if back == 0 || r.u32(BACK_PITCH) != 1280 {
            return;
        }
        let split = r.u8(SPLIT) != 0;
        let view = r.u32(CAMERA_INDEX);
        frame(|f| f.refresh.unlock(split, view));
        // The first split unlock still contains the previous right camera.
        if split && view != 1 {
            return;
        }
        let c = context();
        let comparing = scene::compare_pending();
        if !comparing && !c.writer && !c.watching {
            return;
        }
        let pixels = r.packet(back, 1280 * 480);
        assert!(!pixels.is_null(), "short software picture");
        if comparing {
            // SAFETY: a full RGB565 image is present until the next display operation.
            unsafe { scene::pixels::compare_hold(pixels, r.u32(SERIAL)) };
        }
        if c.writer || c.watching {
            let elapsed = if c.writer {
                micros().wrapping_sub(frame(|f| f.stages.update))
            } else {
                0
            };
            // SAFETY: the recorder copies the picture synchronously.
            // A viewer may open a panel here. No observer is borrowed.
            unsafe { crate::lifecycle::picture(pixels, elapsed) };
        }
    })
}

pub(crate) fn present() {
    if wide::running() {
        return;
    }
    let c = context();
    let requested = !c.probe
        && c.local
        && frame(|f| f.pending && f.visit.timing.updated(c.sample))
        && !mainmenu_ffi::modal()
        && scene::play_ready(c.update);
    let due = frame(|f| f.request(requested));
    if due {
        report(c);
    }
}

pub(crate) struct Delivery {
    pub(crate) gap_us: u32,
    pub(crate) update_draw_us: u32,
    pub(crate) draw_submit_us: u32,
}

fn focused() -> bool {
    const INPUT: u64 = 0x200;
    const HIDDEN: u64 = 8;
    const MINIMIZED: u64 = 0x40;
    let w = current();
    // SAFETY: the live SDL thread owns the window for this query.
    !w.is_null() && unsafe { SDL_GetWindowFlags(w) } & (INPUT | HIDDEN | MINIMIZED) == INPUT
}

pub(crate) fn submit(valid: bool, classic: bool, delta: u32) -> Option<Delivery> {
    let c = context();
    let (pending, previous, updated) = frame(|f| {
        let v = &f.visit.timing;
        (f.pending, v.last, v.updated(c.sample))
    });
    let playable = pending && c.local && valid;
    let world = playable && updated;
    let tape = if c.writer { c.tick } else { 0 };
    if pending {
        let us = micros();
        let phase = records(|r| r.u32(PHASE));
        let first = frame(|f| {
            let v = &mut f.visit.timing;
            if !c.live {
                return false;
            }
            let turn = c.update.wrapping_sub(c.first).wrapping_add(1);
            v.submit(c.sample, turn, tape, f.stages, us, phase == PLAY);
            v.submitted == 1
        });
        if first {
            crate::log!(
                "visit-frame id={} tick={} phase={phase} ms={}",
                c.id,
                c.update,
                (sdl_ffi::ticks() as u32).wrapping_sub(c.start)
            );
        }
        frame(|f| f.submit(us, c.update, phase, c.trace));
    }
    let focus = world && focused();
    frame(|f| {
        let last = f.visit.timing.last;
        let submit = world.then_some(Submission {
            update: c.update,
            tape,
            delta,
            hd: !classic,
            stages: f.stages,
            hook: last,
        });
        f.measure(playable, submit, previous, focus);
        playable.then_some(Delivery {
            gap_us: if previous != 0 {
                last.wrapping_sub(previous)
            } else {
                0
            },
            update_draw_us: f.visit.timing.update_draw_us,
            draw_submit_us: last.wrapping_sub(f.stages.draw),
        })
    })
}

pub(crate) fn original_play() -> bool {
    records(|r| r.u32(PHASE) == PLAY) && !scene::active() && !mainmenu_ffi::modal()
}

pub(crate) fn game(w: i32, h: i32, out_w: i32, out_h: i32) -> bool {
    use scene::window::Swap;
    frame(|f| f.quick_menu = false);
    if w != 640 || h != 480 || mainmenu_ffi::modal() {
        frame(|f| f.visit.output.interrupt());
        return false;
    }
    let quick = scene::setup(mainmenu_ffi::fc_mainmenu_active() != 0)
        && crate::mainmenu::fits(out_w, out_h);
    let measuring = frame(|f| {
        f.quick_menu = quick;
        f.visit.output.pending().is_some_and(|s| s.hd)
    });
    let begin = if measuring { micros() } else { 0 };
    let swap = scene::window::present(out_w, out_h);
    if frame(|f| f.visit.output.pending().is_some_and(|s| s.hd)) {
        let end = micros();
        let image = match swap {
            Swap::Shown(serial) => serial,
            Swap::Software | Swap::Held => 0,
        };
        frame(|f| f.visit.output.presented(image, begin, end));
    }
    !matches!(swap, Swap::Software)
}

pub(crate) unsafe fn pixels(renderer: *mut c_void) {
    let (measuring, first) = frame(|f| {
        (
            f.visit.output.pending().is_some(),
            f.visit.timing.submitted == 1,
        )
    });
    let begin = if measuring { micros() } else { 0 };
    // SAFETY: called by the owning screen with its live SDL renderer.
    let shown = unsafe { SDL_RenderPresent(renderer) };
    if let Some(s) = frame(|f| f.visit.output.pending()) {
        let end = micros();
        frame(|f| {
            f.visit
                .output
                .presented(if shown { s.update } else { 0 }, begin, end)
        });
    }
    // An offscreen probe can present successfully without keyboard focus,
    // so it has no pending timing sample.
    if first && shown && crate::app::probe() && original_play() {
        scene::window::probe_software_frame();
    }
}

pub(crate) fn defer(flip: bool, unchanged: bool, elapsed: u32) -> bool {
    let limit = if unchanged { 250 } else { 15 };
    if flip || elapsed >= limit {
        return false;
    }
    let (ready, menu) = frame(|f| f.priority(unchanged));
    if ready || (menu && mainmenu_ffi::fc_mainmenu_refresh_due(current(), elapsed) != 0) {
        return false;
    }
    frame(|f| f.deferred(limit, elapsed));
    true
}
