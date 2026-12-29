//! Offscreen probes borrow the same renderer without opening an SDL
//! window, registering a cache or changing the user's current display.
use super::*;
use core::{
    ffi::{c_char, c_void},
    ptr,
};
type Loader = unsafe extern "C" fn(*const c_char) -> *const c_void;
type Handle = *mut Renderer;

#[unsafe(no_mangle)]
unsafe extern "C" fn hd_render_create(
    loader: Option<Loader>,
    error: *mut c_char,
    size: usize,
) -> Handle {
    let mut diagnostic = Diagnostic::new();
    let result = loader.and_then(|get| {
        // SAFETY: the probe owns a current GL 3.3 context and resolves
        // each complete name with the system calling convention.
        let api = unsafe { Api::load(|name| get(name.as_ptr())) }
            .map_err(|why| diagnostic.set(why))
            .ok()?;
        Renderer::new(api, None, &mut diagnostic)
    });
    if !error.is_null() && size > 0 {
        let n = diagnostic.bytes().len().min(size - 1);
        // SAFETY: the probe offers size bytes including the terminator.
        unsafe {
            error
                .cast::<u8>()
                .copy_from_nonoverlapping(diagnostic.bytes().as_ptr(), n);
            error.add(n).write(0);
        }
    }
    result.map_or(ptr::null_mut(), Box::into_raw)
}

#[unsafe(no_mangle)]
unsafe extern "C" fn hd_render_shutdown(handle: Handle) {
    if !handle.is_null() {
        // SAFETY: the probe returns the unique live renderer with its
        // original GL context still current.
        let mut r = unsafe { Box::from_raw(handle) };
        r.commands.shutdown(&r.api);
    }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn hd_render_reset(handle: Handle) {
    // SAFETY: this operation owns the renderer for the synchronous reset.
    if let Some(r) = unsafe { handle.as_mut() } {
        r.reset();
    }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn hd_render_drop_targets(handle: Handle) {
    // SAFETY: the probe detaches any external framebuffer before dropping.
    if let Some(r) = unsafe { handle.as_mut() } {
        r.commands.drop_targets(&r.api);
    }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn hd_render_texture(handle: *const Renderer) -> u32 {
    // SAFETY: this returns only a name and borrows no pixel storage.
    unsafe { handle.as_ref() }.map_or(0, Renderer::image)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn hd_render_prepare_effects(handle: Handle, mode: i32, look: i32) -> i32 {
    // SAFETY: preparation runs on an exclusive current renderer.
    unsafe { handle.as_mut() }.map_or(-1, |r| r.commands.warm(&r.api, mode, look))
}
#[unsafe(no_mangle)]
unsafe extern "C" fn hd_render_prepare(
    handle: Handle,
    mode: i32,
    pages: *const Page,
    out: *mut Stats,
) {
    if out.is_null() {
        return;
    }
    let mut s = Stats::default();
    // SAFETY: the probe lends all pages and a separate writable result.
    unsafe {
        if let Some(r) = handle.as_mut() {
            r.prepare(mode, pages, &mut s);
        }
        out.write(s);
    }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn hd_render_frame(
    handle: Handle,
    frame: *const Frame,
    out: *mut Stats,
) -> FrameResult {
    let mut s = Stats::default();
    // SAFETY: frame storage is valid through the call. A null result
    // discards statistics and a null renderer receives a refusal.
    unsafe {
        let result = if let Some(r) = handle.as_mut() {
            r.frame(frame, &mut s)
        } else {
            s.refuse(0, "missing renderer");
            FrameResult::Refused
        };
        if !out.is_null() {
            out.write(s);
        }
        result
    }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn hd_render_preview_mode(
    handle: Handle,
    look: i32,
    mode: i32,
    out: *mut Stats,
) -> u32 {
    if out.is_null() {
        return 0;
    }
    let mut s = Stats::default();
    // SAFETY: the output is writable and independent of both cameras.
    unsafe {
        let image = handle.as_mut().map_or(0, |r| r.preview(look, mode, &mut s));
        out.write(s);
        image
    }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn hd_render_preview(handle: Handle, look: i32, unavailable: *mut i32) -> u32 {
    // SAFETY: the last complete camera is live until the next decode.
    unsafe {
        let Some(r) = handle.as_mut() else {
            return 0;
        };
        let Some(style) = r
            .retained
            .and_then(|i| r.scene.as_ref().camera(i))
            .map(|v| v.presentation)
        else {
            return 0;
        };
        let image = r.preview(look, style.texture_mode, &mut Stats::default());
        if image != 0 && !unavailable.is_null() {
            unavailable.write(i32::from(r.commands.samples.disabled));
        }
        image
    }
}
