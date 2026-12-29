//! Last frame shared by Pause and replay inspection. The Classic copy
//! belongs to this presenter. The SDL texture is a second, independent
//! copy that remains frozen until a replacement upload succeeds.
use crate::{
    exclusive::State,
    input::{controller::Mode, inspection},
    mission::phase,
    panel::Check,
    render::{
        classic::{BYTES, Frame, STRIDE},
        output::{ORIGINAL, Pixels, classic_fit},
    },
    replay::pause::Step,
    sdl_ffi::{
        self,
        canvas::{Canvas, Texture},
        events::{self, Event},
        video::*,
    },
};
use core::{
    ffi::c_void,
    ptr, slice,
    sync::atomic::{AtomicBool, Ordering},
};

type Handle = *mut c_void;
type Draw = unsafe extern "C" fn(Handle, *const Rect, *const FRect, u32) -> i32;

#[cfg(not(feature = "module-tests"))]
use crate::render_ffi::presentation as host;
#[cfg(feature = "module-tests")]
mod host {
    use super::*;
    unsafe extern "C" {
        fn fc_appearance() -> i32;
        fn fc_session_current_phase() -> u32;
        fn fc_game_window() -> Handle;
        fn fc_scene_active() -> i32;
        fn fc_scene_pause_frame() -> *mut Surface;
    }
    // SAFETY: the isolated desktop fixture owns the current session,
    // the hidden window and any surface it hands off for this visit.
    pub fn appearance() -> i32 {
        unsafe { fc_appearance() }
    }
    pub fn phase() -> u32 {
        unsafe { fc_session_current_phase() }
    }
    pub fn window() -> Handle {
        unsafe { fc_game_window() }
    }
    pub fn active() -> bool {
        unsafe { fc_scene_active() != 0 }
    }
    pub fn pause_frame() -> *mut Surface {
        unsafe { fc_scene_pause_frame() }
    }
}

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_screen_settings(bars: *mut i32, fullscreen: *mut i32) -> *const core::ffi::c_char;
    #[cfg(feature = "module-tests")]
    fn fc_post_close();
}

static CLASSIC: State<Frame> = State::new(Frame::new());
static INSPECTING: AtomicBool = AtomicBool::new(false);
static SCENE: State<Option<Backdrop>> = State::new(None);
struct Backdrop {
    texture: Texture,
    size: Pixels,
    integer: bool,
    flipped: bool,
}

fn classic<R>(f: impl FnOnce(&mut Frame) -> R) -> R {
    CLASSIC
        .try_with(f)
        .expect("nested Classic picture mutation")
}

fn replace(next: Option<Backdrop>) {
    let previous = SCENE
        .try_with(|current| core::mem::replace(current, next))
        .expect("nested pause replacement");
    if let Some(old) = previous {
        // SAFETY: the game closes Pause before the owning renderer.
        unsafe { old.texture.retire() }
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_panel_game_frame(
    data: *const u8,
    w: i32,
    h: i32,
    pitch: i32,
    bpp: i32,
) {
    let current = host::phase();
    if current == phase::PAUSE {
        return;
    }
    let valid = current == phase::PLAY
        && !data.is_null()
        && (Pixels { w, h }) == ORIGINAL
        && bpp == 16
        && pitch >= STRIDE as i32;
    if !valid {
        classic(|frame| frame.ready = false);
        return;
    }
    let look = host::appearance();
    let pitch = pitch as usize;
    // SAFETY: the presenter lends 480 rows of 640 native RGB565 values.
    // The last row need not have trailing padding.
    let bytes = unsafe { slice::from_raw_parts(data, (h as usize - 1) * pitch + STRIDE) };
    classic(|frame| {
        frame.copy(bytes, pitch, look);
        frame.ready = true;
    });
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_panel_software_picture() -> *const u8 {
    // The caller copies the adjusted image before the next game callback.
    classic(|frame| {
        if frame.adjusted() {
            frame.pixels().as_ptr().cast()
        } else {
            ptr::null()
        }
    })
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_pixels(ready: *mut i32) -> *const u16 {
    classic(|frame| {
        // SAFETY: the fixture lends a writable result when supplied.
        if !ready.is_null() {
            unsafe { ready.write(frame.ready.into()) }
        }
        frame.pixels().as_ptr()
    })
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_panel_classic_frame(history: *const u8) -> *mut Surface {
    if !history.is_null() {
        let look = host::appearance();
        // SAFETY: cached pictures are tightly packed and disjoint from the
        // presenter. Copy the full picture before releasing the cache.
        let bytes = unsafe { slice::from_raw_parts(history, BYTES) };
        classic(|frame| frame.copy(bytes, STRIDE, look));
    }
    let data = classic(|frame| frame.pixels().as_mut_ptr());
    // SAFETY: SDL borrows this static storage for a synchronous texture
    // upload. The surface is read-only and destroyed before another copy.
    unsafe { SDL_CreateSurfaceFrom(ORIGINAL.w, ORIGINAL.h, RGB565, data.cast(), STRIDE as i32) }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_panel_pause_end() {
    classic(|frame| frame.ready = false);
    replace(None);
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_panel_pause_image(surface: *mut Surface, hd: i32) -> i32 {
    let win = host::window();
    if win.is_null() || surface.is_null() || inspecting() {
        return 0;
    }
    // SAFETY: the window and surface remain live during the upload.
    let Some(canvas) = (unsafe { Canvas::borrow(SDL_GetRenderer(win), ptr::null_mut()) }) else {
        return 0;
    };
    let size = unsafe {
        Pixels {
            w: (*surface).w,
            h: (*surface).h,
        }
    };
    if size.w <= 0 || size.h <= 0 {
        return 0;
    }
    let (integer, linear) = if hd != 0 {
        (false, true)
    } else {
        #[cfg(feature = "module-tests")]
        // SAFETY: the standalone fixture returns a terminated display setting.
        let filter = unsafe {
            core::ffi::CStr::from_ptr(fc_screen_settings(ptr::null_mut(), ptr::null_mut()))
        };
        #[cfg(not(feature = "module-tests"))]
        let filter = crate::sdl_ffi::screen::scale().name();
        (
            filter == c"integer",
            filter != c"integer" && filter != c"nearest",
        )
    };
    // SAFETY: texture creation copies all pixels during this call.
    let Some(texture) = (unsafe { Texture::opaque(&canvas, surface, linear) }) else {
        return 0;
    };
    replace(Some(Backdrop {
        texture,
        size,
        integer,
        flipped: hd != 0,
    }));
    1
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_panel_pause_begin() {
    let mut surface = host::pause_frame();
    if surface.is_null() && classic(|frame| frame.ready) && !host::active() {
        // SAFETY: no history means the existing held copy.
        surface = unsafe { fc_panel_classic_frame(ptr::null()) };
    }
    if surface.is_null() {
        return;
    }
    // SAFETY: the scene handed over one surface, which we retire even
    // if this renderer cannot install it as a texture.
    unsafe {
        let hd = (*surface).format != RGB565;
        if !hd {
            crate::log!("pause backdrop software 640x480");
        }
        fc_panel_pause_image(surface, hd.into());
        SDL_DestroySurface(surface);
    }
}

pub(crate) fn inspecting() -> bool {
    INSPECTING.load(Ordering::Relaxed)
}

pub(crate) fn draw_pause(window: Handle, draw: Option<Draw>) -> bool {
    let Some((size, integer, flipped)) = SCENE
        .try_with(|current| current.as_ref().map(|s| (s.size, s.integer, s.flipped)))
        .flatten()
    else {
        return false;
    };
    // SAFETY: this window is retained for the duration of a panel visit.
    let renderer = unsafe { SDL_GetRenderer(window) };
    let Some(canvas) = (unsafe { Canvas::borrow(renderer, ptr::null_mut()) }) else {
        return false;
    };
    let (mut w, mut h) = (0, 0);
    // SAFETY: disjoint writable output words and the current renderer.
    if !unsafe { SDL_GetCurrentRenderOutputSize(renderer, &mut w, &mut h) } || w < 2 || h < 2 {
        return false;
    }
    let content = if integer {
        classic_fit(w, h, true)
    } else {
        size.fit(w, h)
    };
    let dest = FRect {
        x: ((w - content.w) / 2) as f32,
        y: ((h - content.h) / 2) as f32,
        w: content.w as f32,
        h: content.h as f32,
    };
    let color = canvas.color();
    canvas.set_color([0, 0, 0, 255]);
    // SAFETY: rendering calls copy their rectangles synchronously. Release
    // the texture borrow before any panel callbacks or presentation.
    let mut ok = unsafe { SDL_RenderClear(renderer) }
        && SCENE
            .try_with(|state| {
                state
                    .as_ref()
                    .and_then(|s| s.texture.get(&canvas))
                    .is_some_and(|texture| {
                        const VERTICAL: i32 = 2;
                        unsafe {
                            SDL_RenderTextureRotated(
                                renderer,
                                texture,
                                ptr::null(),
                                &dest,
                                0.,
                                ptr::null(),
                                if flipped { VERTICAL } else { 0 },
                            )
                        }
                    })
            })
            .unwrap_or(false);
    if ok && let Some(paint) = draw {
        // The menu always spans the full 4:3 field, independently of
        // integer bars or the width of the frozen gameplay underneath.
        let menu = ORIGINAL.fit(w, h);
        let panel = Rect {
            x: (w - menu.w) / 2,
            y: (h - menu.h) / 2,
            w: menu.w,
            h: menu.h,
        };
        // SAFETY: the dialog borrows both rectangles only for this paint.
        ok = unsafe { paint(renderer, &panel, &dest, 0x7300_0000) } != 0;
    }
    canvas.set_color(color);
    if ok {
        // SAFETY: the renderer survives presentation.
        unsafe { SDL_RenderPresent(renderer) };
    } else if draw.is_some() {
        fc_panel_pause_end();
    }
    ok
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_panel_draw_pause(window: Handle, draw: Option<Draw>) -> i32 {
    (!window.is_null() && draw_pause(window, draw)).into()
}

fn run(window: Handle, check: Check, until: u64) -> Step {
    let mut redraw = true;
    loop {
        if check.is_some_and(|abort| abort(ptr::null_mut()) < 0) {
            return Step::Back;
        }
        // SAFETY: the viewer owns this live window for the entire loop.
        if redraw && unsafe { SDL_GetWindowFlags(window) } & 0x40 == 0 {
            if !draw_pause(window, None) {
                return Step::Unavailable;
            }
            redraw = false;
        }
        crate::input_ffi::pad::pump(Mode::Panel);
        let wait = inspection::wait(sdl_ffi::ticks(), until);
        let Some(event) = Event::wait(wait) else {
            if until != 0 && sdl_ffi::ticks() >= until {
                return Step::Play;
            }
            continue;
        };
        match event.kind() {
            events::QUIT | events::CLOSE => {
                #[cfg(not(feature = "module-tests"))]
                crate::input_ffi::fc_post_close();
                #[cfg(feature = "module-tests")]
                // SAFETY: the desktop fixture supplies the close observer.
                unsafe {
                    fc_post_close()
                };
                return Step::Back;
            }
            events::RESIZED | events::PIXELS_CHANGED | events::EXPOSED | events::RESTORED => {
                redraw = true
            }
            events::MOUSE_DOWN => return Step::Back,
            events::PAD_DOWN
                if crate::input_ffi::pad::enabled() && event.pad_press() == Some(events::START) =>
            {
                return Step::Back;
            }
            _ => {
                if let Some((scan, modifiers, repeat)) = event.key_press()
                    && let Some(step) = inspection::key(scan, modifiers, repeat)
                {
                    return step;
                }
            }
        }
    }
}

/// Keep the cursor hidden and the controller armed across consecutive
/// pictures. Dismissal, stepping and editing all leave the inspector.
pub(crate) fn inspect(check: Check, until: u64) -> Step {
    let window = host::window();
    if window.is_null()
        || !SCENE.try_with(|s| s.is_some()).unwrap_or(false)
        || inspecting()
        || crate::panel_ffi::active()
    {
        return Step::Unavailable;
    }
    if crate::input_ffi::closing() {
        return Step::Back;
    }
    INSPECTING.store(true, Ordering::Relaxed);
    // SAFETY: only the desktop thread changes cursor and pad state.
    let visible = unsafe { events::SDL_CursorVisible() };
    unsafe { events::SDL_HideCursor() };
    let step = run(window, check, until);
    if step != Step::Play {
        crate::input_ffi::pad::pump(Mode::Off);
        unsafe {
            if visible {
                events::SDL_ShowCursor()
            } else {
                events::SDL_HideCursor()
            }
        };
    }
    INSPECTING.store(false, Ordering::Relaxed);
    if let Some(id) = inspection::report(step) {
        let size = SCENE
            .try_with(|state| state.as_ref().map(|s| s.size))
            .flatten()
            .unwrap_or_default();
        crate::log!("replay inspect frame={}x{} step={}", size.w, size.h, id);
    }
    step
}
