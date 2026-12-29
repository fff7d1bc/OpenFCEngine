//! Window startup tries the user's renderer, then OpenGL when GPU
//! selection failed, and finally software. SDL owns every accepted handle.
use super::*;
use crate::sdl_ffi::runtime::{SDL_InitSubSystem, SDL_QuitSubSystem, SDL_free};
use crate::sdl_ffi::{callbacks, ticks};
use core::ptr;

const VIDEO: u32 = 0x20;
const RESIZABLE: u64 = 0x20;

unsafe extern "C" {
    fn getenv(key: *const c_char) -> *const c_char;
    fn atoi(number: *const c_char) -> i32;
    fn SDL_CreateWindow(title: *const c_char, width: i32, height: i32, flags: u64) -> Handle;
    fn SDL_DestroyWindow(window: Handle);
    fn SDL_CreateRenderer(window: Handle, name: *const c_char) -> Handle;
    fn SDL_DestroyRenderer(renderer: Handle);
    fn SDL_SetDefaultTextureScaleMode(renderer: Handle, mode: i32) -> bool;
    fn SDL_SetRenderVSync(renderer: Handle, interval: i32) -> bool;
}

// Wayland can report the primary display until it maps the first buffer.
// The first commit negotiates scale, then the compositor can assign the
// configured surface to its output. Resolve both before restoring a size.
fn map_wayland(window: Handle, renderer: Handle) {
    // SAFETY: the screen owns both handles. No game frame is in flight.
    unsafe {
        let mut count = 0;
        SDL_free(SDL_GetDisplays(&mut count).cast());
        if count < 2 {
            return;
        }
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        for _ in 0..2 {
            if !SDL_RenderClear(renderer) || !SDL_RenderPresent(renderer) || !SDL_SyncWindow(window)
            {
                crate::log!("[screen] initial Wayland placement pending");
                break;
            }
        }
    }
}

#[cfg(not(feature = "module-tests"))]
pub(crate) fn desktop() -> Pixels {
    unsafe extern "C" {
        fn SDL_WasInit(flags: u32) -> u32;
    }
    // SAFETY: query only the active video system. Copy its display size
    // before SDL can change or retire the mode.
    unsafe {
        if SDL_WasInit(VIDEO) == 0 {
            return Pixels::default();
        }
        let window = state().window;
        let mut id = if window.is_null() {
            0
        } else {
            SDL_GetDisplayForWindow(window)
        };
        if id == 0 {
            id = SDL_GetPrimaryDisplay()
        }
        SDL_GetDesktopDisplayMode(id)
            .as_ref()
            .map_or_else(Pixels::default, |m| Pixels { w: m.w, h: m.h })
    }
}

fn renderer(window: Handle) -> Handle {
    // SAFETY: the owner keeps the window alive until renderer teardown.
    // Read each SDL string before releasing the corresponding resource.
    unsafe {
        let hint = SDL_GetHint(c"SDL_RENDER_DRIVER".as_ptr());
        let mut try_gl = player().has_renderer()
            && !hint.is_null()
            && CStr::from_ptr(hint).to_bytes().eq_ignore_ascii_case(b"gpu");
        let mut request = None;
        loop {
            let r = SDL_CreateRenderer(window, request.map_or(ptr::null(), CStr::as_ptr));
            let mut last = request == Some(c"software");
            if r.is_null() {
                crate::log!(
                    "[screen] renderer unavailable, {}",
                    CStr::from_ptr(SDL_GetError()).to_string_lossy()
                );
            } else {
                SDL_SetDefaultTextureScaleMode(r, 0);
                if SDL_GetHintBoolean(c"SDL_RENDER_VSYNC".as_ptr(), true) {
                    SDL_SetRenderVSync(r, 1);
                }
                if player().accept_renderer(r) {
                    return r;
                }
                let name = CStr::from_ptr(SDL_GetRendererName(r));
                crate::log!(
                    "[screen] renderer {} rejected, {}",
                    name.to_string_lossy(),
                    CStr::from_ptr(SDL_GetError()).to_string_lossy()
                );
                last = name == c"software";
                try_gl = name == c"gpu";
                SDL_DestroyRenderer(r);
            }
            if last {
                return ptr::null_mut();
            }
            request = Some(if try_gl { c"opengl" } else { c"software" });
            try_gl = false;
        }
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_screen_close() {
    let s = state();
    if !s.renderer.is_null() {
        // SAFETY: the setup cache belongs to this renderer.
        unsafe { player().retire(s.renderer) }
    }
    callbacks::clear();
    pixels::release();
    // SAFETY: ownership order is layers, then renderer, then window.
    unsafe {
        if !s.renderer.is_null() {
            SDL_DestroyRenderer(s.renderer)
        }
        if !s.window.is_null() {
            SDL_DestroyWindow(s.window)
        }
        if s.video {
            SDL_QuitSubSystem(VIDEO)
        }
    }
    update(|s| *s = Screen::default())
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_screen_open(title: *const c_char, headless: i32) -> i32 {
    // SDL ticks can start at zero. Make the first pump and presentation
    // eligible immediately, including a fast headless startup.
    let now = ticks() as u32;
    update(|s| {
        s.image = Image {
            size: ORIGINAL,
            ..Default::default()
        };
        s.dirty = true;
        s.last_present = now.wrapping_sub(250);
        s.last_pump = now.wrapping_sub(100);
    });
    if headless != 0 {
        return 0;
    }
    // SAFETY: the caller lends a terminated title for this startup.
    // Record each ownership transfer so failure can use normal shutdown.
    unsafe {
        let limit = getenv(c"FC_MAX_FPS".as_ptr());
        let max_fps = if limit.is_null() { 60 } else { atoi(limit) };
        let trace = !getenv(c"FC_PRESENT_TRACE".as_ptr()).is_null();
        update(|s| {
            s.max_fps = max_fps;
            s.trace = trace
        });
        SDL_SetHint(c"SDL_NO_SIGNAL_HANDLERS".as_ptr(), c"1".as_ptr());
        if SDL_InitSubSystem(VIDEO) {
            let owner = SDL_GetCurrentThreadID();
            update(|s| {
                s.video = true;
                s.thread = owner
            });
            let window =
                SDL_CreateWindow(title, 1280, 960, RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
            if !window.is_null() {
                update(|s| s.window = window);
                let renderer = renderer(window);
                if !renderer.is_null() {
                    update(|s| s.renderer = renderer);
                    SDL_HideCursor();
                    let driver = CStr::from_ptr(SDL_GetCurrentVideoDriver());
                    if driver == c"wayland" {
                        map_wayland(window, renderer);
                    }
                    crate::log!(
                        "[screen] {}, renderer {}, scaling {} (F12), fullscreen F11",
                        driver.to_string_lossy(),
                        CStr::from_ptr(SDL_GetRendererName(renderer)).to_string_lossy(),
                        settings().scale.name().to_string_lossy()
                    );
                    return 0;
                }
            }
        }
        crate::log!(
            "[screen] cannot open window, {}",
            CStr::from_ptr(SDL_GetError()).to_string_lossy()
        );
    }
    fc_screen_close();
    -1
}
