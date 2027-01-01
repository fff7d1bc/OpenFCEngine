//! A window refresh reuses the current frame. Preparing a camera view
//! again here could consume gameplay randomness between turns. That work
//! belongs to `actors_ffi::tick`. A completed HD pass owns the swap.
use super::*;
use crate::sdl_ffi::{SDL_GetPerformanceFrequency, counter, ticks};
unsafe extern "C" {
    fn SDL_PumpEvents();
    fn SDL_DelayNS(ns: u64);
}

fn defer(flip: bool, unchanged: bool, now: u32) -> bool {
    let elapsed = now.wrapping_sub(state().last_present);
    player()
        .defer(flip, unchanged, elapsed)
        .unwrap_or(!flip && elapsed < if unchanged { 250 } else { 15 })
}

pub(super) fn publish(flip: bool) {
    let s = state();
    if s.renderer.is_null() || unsafe { SDL_GetCurrentThreadID() } != s.thread {
        return;
    }
    let now = ticks() as u32;
    if defer(flip, false, now) {
        return;
    }
    // A long load can publish several frames between session polls.
    // Check eligibility again after pumping because focus can change.
    if now.wrapping_sub(state().last_pump) >= 100 {
        unsafe { SDL_PumpEvents() }
        update(|s| s.last_pump = now)
    }
    refresh(flip)
}

fn wait_for_refresh() {
    // SAFETY: query the current display on the SDL thread and read the
    // borrowed mode before any other SDL call.
    let refresh = unsafe {
        let id = SDL_GetDisplayForWindow(state().window);
        SDL_GetCurrentDisplayMode(id)
            .as_ref()
            .filter(|m| m.refresh >= 1.)
            .map_or(60, |m| (m.refresh + 0.5) as i32)
    };
    let frequency = unsafe { SDL_GetPerformanceFrequency() };
    let begin = counter();
    let due = update(|s| s.clock.due(begin, frequency, refresh, s.max_fps));
    if begin >= due {
        return;
    }
    // Leave the last 200 microseconds to the high-resolution counter.
    let margin = frequency / 5000;
    if due - begin > margin {
        let seconds = (due - begin - margin) as f64 / frequency as f64;
        unsafe { SDL_DelayNS((seconds * 1e9) as u64) }
    }
    while counter() < due {
        core::hint::spin_loop()
    }
}

pub(super) fn refresh(flip: bool) {
    refresh_with(flip, |_| {})
}

pub(super) fn refresh_with(flip: bool, inset: impl FnOnce(Rect)) {
    let image = state().image;
    if image.data.is_null() {
        return;
    }
    update(|s| s.shown.source = image.size);
    let now = ticks() as u32;
    let s = state();
    if defer(flip, !s.dirty && s.presented == s.published, now) {
        return;
    }
    update(|s| {
        s.last_present = now;
        s.presented = s.published;
        s.dirty = false
    });
    // SAFETY: the display lends complete RGB565 rows for this refresh.
    unsafe { player().frame(image.data, image.size.w, image.size.h, image.pitch) }
    let renderer = state().renderer;
    if renderer.is_null() {
        return;
    }
    let output = output_size(renderer);
    let scale = if original() {
        settings().scale
    } else {
        Scale::Sharp
    };
    let layout = Layout::fit(image.size, output, scale);
    update(|s| s.shown = layout);
    // SAFETY: the screen retains the renderer until the refresh completes.
    unsafe {
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    }
    if player().scene(image.size.w, image.size.h, output.w, output.h) {
        return;
    }
    pixels::draw(
        renderer,
        image,
        layout,
        output,
        scale,
        !settings().bars_off,
        inset,
    );
    if flip {
        wait_for_refresh()
    }
    // SAFETY: the screen still owns this renderer on the SDL thread.
    if !unsafe { player().show(renderer) } {
        unsafe {
            SDL_RenderPresent(renderer);
        }
    }
    if flip {
        let after = counter();
        update(|s| s.clock.previous_present = after)
    }
    if state().trace {
        trace(flip)
    }
}

#[derive(Default, Clone, Copy)]
struct Sample {
    start: u32,
    previous: u32,
    frames: u32,
    flips: u32,
    longest: u32,
    late: u32,
}
fn trace(flip: bool) {
    static SAMPLE: State<Option<Sample>> = State::new(None);
    let now = ticks() as u32;
    let clock = state().clock;
    let mut trace = SAMPLE
        .try_with(|s| s.take().unwrap_or_default())
        .expect("recursive frame trace");
    if trace.frames == 0 {
        trace.start = now
    }
    if trace.previous != 0 {
        let gap = now.wrapping_sub(trace.previous);
        trace.longest = trace.longest.max(gap);
        if flip && gap.wrapping_mul(clock.refresh as u32) > 1500 * (clock.intervals as u32) {
            trace.late += 1
        }
    }
    trace.previous = now;
    trace.frames += 1;
    trace.flips += u32::from(flip);
    let elapsed = now.wrapping_sub(trace.start);
    if elapsed >= 5000 {
        crate::log!(
            "[screen] {:.1} frames/s, {} flips, max gap {} ms, {} intervals at {} Hz, {} late",
            f64::from(trace.frames) * 1000. / f64::from(elapsed),
            trace.flips,
            trace.longest,
            clock.intervals,
            clock.refresh,
            trace.late
        );
        trace = Sample {
            previous: now,
            ..Default::default()
        };
    }
    SAMPLE
        .try_with(|s| *s = Some(trace))
        .expect("recursive frame trace");
}
