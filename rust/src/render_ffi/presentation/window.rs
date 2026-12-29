//! Window coordinates, drawable pixels and the SDL renderer output may
//! all differ. Only drawable pixels determine the HD viewport.
use super::*;
use crate::sdl_ffi::gpu::{SDL_GetGPUDeviceDriver, SDL_GetGPURendererDevice};

unsafe extern "C" {
    fn SDL_GetWindowDisplayScale(window: Handle) -> f32;
}

#[derive(Clone, Copy, Default, PartialEq, Eq)]
pub(super) struct Screen {
    pub window: Pixels,
    pub renderer: Pixels,
    pub drawable: Pixels,
    fullscreen: bool,
    display: u32,
}

pub(super) fn id(window: Handle) -> u32 {
    // SAFETY: the screen owner holds its window open.
    unsafe { SDL_GetWindowID(window) }
}
fn fullscreen(window: Handle) -> bool {
    // SAFETY: SDL_WINDOW_FULLSCREEN is bit zero.
    unsafe { SDL_GetWindowFlags(window) & 1 != 0 }
}

fn dimensions(window: Handle) -> Screen {
    let mut next = Screen::default();
    // SAFETY: the screen owns the window and its renderer until close.
    unsafe {
        next.display = SDL_GetDisplayForWindow(window);
        next.fullscreen = fullscreen(window);
        SDL_GetWindowSize(window, &mut next.window.w, &mut next.window.h);
        SDL_GetWindowSizeInPixels(window, &mut next.drawable.w, &mut next.drawable.h);
        let renderer = SDL_GetRenderer(window);
        if !renderer.is_null() {
            SDL_GetRenderOutputSize(renderer, &mut next.renderer.w, &mut next.renderer.h);
        }
    }
    next
}

/// A software visit has no HD scene swap to identify its actual drawable.
/// Sample the window once after the first successful gameplay presentation.
pub(crate) fn probe_software_frame() {
    let s = dimensions(window());
    crate::log!(
        "software frame window={}x{} output={}x{} drawable={}x{}",
        s.window.w,
        s.window.h,
        s.renderer.w,
        s.renderer.h,
        s.drawable.w,
        s.drawable.h,
    );
}

pub(super) fn measure(window: Handle) {
    if window.is_null() {
        return;
    }
    let s = state();
    let next = dimensions(window);
    if DIRTY.swap(false, Ordering::Relaxed) || next != s.screen {
        // SAFETY: copy the SDL-owned mode before the next video call.
        let desktop = unsafe { SDL_GetDesktopDisplayMode(next.display).as_ref() }
            .map_or(Pixels::default(), |d| Pixels { w: d.w, h: d.h });
        // At 200% Windows can report scale 2 and density 1. The drawable
        // above is authoritative even when fractional sizes round differently.
        let scale = unsafe { SDL_GetWindowDisplayScale(window) };
        let density = next.drawable.w as f32 / next.window.w.max(1) as f32;
        let target = s.timeline.target;
        crate::log!(
            "video display={} desktop={}x{} display_scale={scale:.2} pixel_density={density:.2} window={}x{} output={}x{} drawable={}x{} requested={}x{} fullscreen={}",
            next.display,
            desktop.w,
            desktop.h,
            next.window.w,
            next.window.h,
            next.renderer.w,
            next.renderer.h,
            next.drawable.w,
            next.drawable.h,
            target.w,
            target.h,
            next.fullscreen as i32
        );
        update(|s| s.screen = next);
    }
}

use crate::frontend_ffi::Sizes;
pub(crate) fn sizes() -> Sizes {
    let win = window();
    measure(win);
    let s = state();
    if s.timeline.active(s.output.attached()) {
        let Pixels { w, h } = s.screen.drawable;
        let game = s.timeline.target;
        return Sizes {
            driver: s.output.name,
            hd: 1,
            game,
            view: game.fit(w, h),
        };
    }
    let mut driver = ptr::null();
    // SAFETY: SDL owns the selected renderer and its immutable name.
    unsafe {
        if !win.is_null() {
            let renderer = SDL_GetRenderer(win);
            if !renderer.is_null() {
                driver = SDL_GetRendererName(renderer);
                if !driver.is_null() && CStr::from_ptr(driver) == c"gpu" {
                    let device = SDL_GetGPURendererDevice(renderer);
                    driver = if device.is_null() {
                        ptr::null()
                    } else {
                        SDL_GetGPUDeviceDriver(device)
                    };
                }
                if !driver.is_null() && CStr::from_ptr(driver) == c"software" {
                    driver = ptr::null()
                }
            }
        }
    }
    Sizes {
        driver,
        hd: 0,
        game: mode::ORIGINAL,
        view: s.screen.renderer,
    }
}

pub(super) unsafe extern "C" fn overlay(
    renderer: Handle,
    texture: Handle,
    dst: *const Rect,
    w: i32,
    h: i32,
) -> i32 {
    if DIRTY.load(Ordering::Relaxed) {
        measure(window())
    }
    let s = state();
    let phase = phase();
    let title = crate::frontend_ffi::mission();
    // SAFETY: the paint callback receives a complete destination rectangle,
    // a live renderer and a temporary menu texture. The UI supplies a
    // terminated mission title and owns no reference to the returned ribbon.
    unsafe {
        if ((s.timeline.map && phase == PLAY) || phase == BOARD) && !title.as_c_str().is_empty() {
            let dst = &*dst;
            let surface =
                crate::panel_ffi::ribbon(title.as_c_str().to_bytes(), dst.h / 480 + 1, false);
            if !surface.is_null() {
                let caption = SDL_CreateTextureFromSurface(renderer, surface);
                if !caption.is_null() {
                    let height = dst.h / 30;
                    let area = FRect {
                        x: (dst.x + dst.h / 60) as f32,
                        y: (dst.y + dst.h - 3 * height / 2) as f32,
                        w: ((*surface).w * height / (*surface).h) as f32,
                        h: height as f32,
                    };
                    SDL_RenderTexture(renderer, caption, ptr::null(), &area);
                    SDL_DestroyTexture(caption);
                }
                SDL_DestroySurface(surface);
            }
            return 1;
        }
        s.paint
            .map_or(0, |paint| paint(renderer, texture, dst, w, h))
    }
}

pub(super) fn labels(output: Backend, target: Pixels, maps: u8, split: bool) {
    if maps == 0 {
        return;
    }
    // SAFETY: title belongs to the running mission. Each renderer consumes
    // the same temporary ribbon synchronously and never retains its pixels.
    unsafe {
        let caption = crate::frontend_ffi::mission();
        let title = caption.as_c_str();
        if title.is_empty() {
            return;
        }
        let width = if split { target.w / 2 } else { target.w };
        let area = if split {
            target.h * 2 / 3
        } else {
            target.h * 4 / 3
        };
        let mut scale = (target.h + 200) / 400;
        if split {
            scale = scale.min((area - target.h / 30) / (6 * title.to_bytes().len() as i32 + 5))
        }
        let surface = crate::panel_ffi::ribbon(title.to_bytes(), scale, true);
        if surface.is_null() {
            return;
        }
        for view in 0..=i32::from(split) {
            if maps & (1 << view) == 0 {
                continue;
            }
            let x = view * width + (width - area) / 2 + target.h / 60;
            if !output.ribbon.expect("map ribbon")(output.state, surface, x, target.h / 60) {
                crate::log!("scene label failed: {}", error());
            }
        }
        SDL_DestroySurface(surface);
    }
}

pub(crate) enum Swap {
    /// Let the screen present the software surface.
    Software,
    /// Keep the front buffer through pause, an incomplete pair or a skipped swap.
    Held,
    /// The backend showed this submission. The serial can wrap to zero.
    Shown(u32),
}

pub(crate) fn present(w: i32, h: i32) -> Swap {
    let s = state();
    let window = window();
    if window != s.window || w < 1 || h < 1 {
        return Swap::Software;
    }
    let phase = phase();
    // The disappearing Pause dialog submits one blank refresh. Preserve
    // the front buffer through that refresh and through split-camera gaps.
    if phase == PAUSE || (phase == PLAY && (s.timeline.first.is_some() || s.timeline.omit)) {
        return Swap::Held;
    }
    if s.timeline.image.is_none() || phase != PLAY {
        return Swap::Software;
    }
    let Some(current) = s.output.enter(s.owner) else {
        return Swap::Software;
    };
    let mut size = Pixels { w, h };
    // SAFETY: this is the bound window of the active context.
    if !unsafe { SDL_GetWindowSizeInPixels(window, &mut size.w, &mut size.h) }
        || size.w < 1
        || size.h < 1
    {
        return Swap::Software;
    }
    let changed = DIRTY.load(Ordering::Relaxed) || size != s.screen.drawable;
    if changed {
        measure(window)
    }
    let Pixels { w, h } = size;
    let dest = s.timeline.target.fit(w, h);
    let rect = Rect {
        x: (w - dest.w) / 2,
        y: (h - dest.h) / 2,
        w: dest.w,
        h: dest.h,
    };
    // SAFETY: the context is current and the renderer reads rect only during present.
    let result = unsafe { s.output.present.expect("present")(s.output.state, &rect) };
    let swap = match result {
        0 => {
            if update(|s| s.timeline.skip()) < 5 {
                crate::log!("scene swap failed: {}", error())
            }
            Swap::Software
        }
        2 => {
            update(|s| s.timeline.skip());
            Swap::Held
        }
        1 => {
            let first = s.timeline.counts.shown == 0;
            if first && s.first_draw != 0 {
                let elapsed = unsafe { SDL_GetTicksNS() }.wrapping_sub(s.first_draw) as f64 / 1e6;
                crate::log!(
                    "scene first presentation renderer={} ms={elapsed:.2}",
                    unsafe { text(s.output.name) }
                );
            }
            if changed || first {
                crate::log!(
                    "scene display={w}x{h} viewport={},{} {}x{} fullscreen={}",
                    rect.x,
                    rect.y,
                    rect.w,
                    rect.h,
                    fullscreen(window) as i32
                );
            }
            let texture = s.output.current_image();
            let serial = update(|s| {
                s.timeline.shown(texture);
                s.timeline.displayed
            });
            Swap::Shown(serial)
        }
        _ => Swap::Software,
    };
    drop(current);
    if result == -1 {
        release()
    }
    swap
}
