//! A viewer can stop before consuming the next input, after a completed
//! image, or while paused. Complete a pending pause before arming another
//! camera. Return to the host before it exits or starts another process.
use super::*;
use crate::pause_ffi::{fc_panel_game_frame, fc_panel_pause_begin, fc_panel_pause_end};

pub(super) fn silence(silent: bool) {
    #[cfg(feature = "module-tests")]
    // SAFETY: the fixture records the synchronous transition by value.
    unsafe {
        fc_watch_silence(silent.into())
    }
    #[cfg(not(feature = "module-tests"))]
    crate::mixer_ffi::device::silence(silent);
}

unsafe extern "C" {
    pub(super) fn fc_watch_hold_audio(hold: i32) -> i32;
    #[cfg(feature = "module-tests")]
    fn fc_watch_silence(silent: i32);
    #[cfg(feature = "module-tests")]
    fn fc_screen_present();
    #[cfg(feature = "module-tests")]
    fn fc_scene_viewer_step(tick: u32, omit: i32);
    #[cfg(feature = "module-tests")]
    fn fc_scene_compare_arm(on: i32);
}

pub(super) fn present() {
    #[cfg(feature = "module-tests")]
    // SAFETY: the isolated screen records the state at each swap.
    unsafe {
        fc_screen_present()
    }
    #[cfg(not(feature = "module-tests"))]
    crate::sdl_ffi::screen::fc_screen_present()
}

fn arm(tick: u32, p: &Playback) {
    #[cfg(feature = "module-tests")]
    // SAFETY: the fixture uses the same order as presentation.
    unsafe {
        fc_scene_viewer_step(tick, p.omitted.into());
        fc_scene_compare_arm((p.armed_tick != 0).into());
    }
    #[cfg(not(feature = "module-tests"))]
    {
        presentation::fc_scene_viewer_step(tick, p.omitted.into());
        presentation::arm(p.armed_tick != 0);
    }
}

/// Shared with the browser only across process handoff. It cannot
/// access these fields until the child exits. Cancellation is separate.
#[repr(C)]
pub(super) struct Shared {
    pub request: Request,
    pub details: Details,
    pub edits: Edits,
}

/// A visit has exclusive access to the child message. It holds no live
/// controls, so presentation can synchronously deliver more input.
pub(super) struct Visit {
    pub shared: *mut Shared,
}

impl Visit {
    pub(super) fn pause(&self, head: u32, reached: bool) -> bool {
        // SAFETY: the mixer remains available until child shutdown.
        let mixer = unsafe { fc_watch_hold_audio(1) } != 0;
        if head != local::with(|s| s.history.latest()) {
            session::discard();
        }
        fc_panel_pause_begin();
        let mut p = local::control();
        let quit = local::cache(|cache| {
            // SAFETY: no other visit can write the mapped message or
            // discard the cache while the panel is reviewing pictures.
            unsafe { review(&mut p, &mut *self.shared, cache.frames(), head, reached) }
        });
        let silent = quit || p.silent();
        local::change(|live| *live = p);
        fc_panel_pause_end();
        // SAFETY: silence takes effect before releasing the held mixer.
        unsafe {
            silence(silent);
            if mixer {
                fc_watch_hold_audio(0);
            }
            quit || session::closing() || session::owner_closed()
        }
    }

    pub(super) fn step(&self, tick: u32, delta: u32) -> bool {
        if local::control().pause_before(tick) {
            present();
            if self.pause(tick.wrapping_sub(1), !local::control().pause) {
                return true;
            }
        }
        let hd = presentation::active();
        let now = crate::sdl_ffi::ticks();
        let armed = local::change(|p| {
            p.step(tick, delta, hd, now);
            *p
        });
        arm(tick, &armed);
        if !local::control().destination.in_progress() {
            let now = crate::sdl_ffi::ticks();
            let delay = local::change(|p| p.pacing.delay(now, delta, p.speed));
            if delay != 0 {
                crate::sdl_ffi::delay(delay)
            }
        }
        false
    }

    pub(super) unsafe fn picture(&self, tick: u32, pixels: *const u8) -> bool {
        let hd = presentation::active();
        let (point, previous) = local::with(|s| {
            let point = Point {
                tick,
                elapsed: s.read().head.elapsed,
            };
            s.history.remember(point);
            (point, s.history.previous())
        });
        let now = crate::sdl_ffi::ticks();
        let (action, outside) =
            local::change(|p| (p.picture(tick, hd, now), p.destination.outside_cache(point)));
        local::cache(|cache| {
            if outside {
                cache.discard()
            } else {
                // SAFETY: unlock has completed both cameras. The host
                // retains their buffers until the next decode.
                unsafe { cache.remember(tick, previous, point.elapsed, pixels) }
            }
        });
        match action {
            Picture::Pause => {
                if hd {
                    present()
                } else {
                    // SAFETY: the final unlock supplies a complete RGB565 surface.
                    unsafe { fc_panel_game_frame(pixels, 640, 480, 1280, 16) }
                }
                self.pause(tick, !local::control().pause)
            }
            Picture::Preview if hd => {
                present();
                false
            }
            _ => false,
        }
    }
}
