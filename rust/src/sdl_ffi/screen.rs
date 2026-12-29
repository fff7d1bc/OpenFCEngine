//! The SDL screen keeps a borrowed front buffer and owns the window,
//! renderer and presentation clock. Pumping without a window still samples
//! the session and publishes the software frame to observers.
pub(crate) mod device;
mod pixels;
mod present;
use super::{
    callbacks::player,
    events::{SDL_HideCursor, SDL_ShowCursor},
    video::*,
    window,
};
use crate::{
    exclusive::State,
    render::{
        output::{ORIGINAL, Pixels},
        screen::{Clock, Layout, Scale},
    },
};
use core::ffi::{CStr, c_char, c_void};

type Handle = *mut c_void;

#[derive(Default, Clone, Copy)]
struct Image {
    data: *const u8,
    size: Pixels,
    pitch: i32,
}

#[derive(Default, Clone, Copy)]
struct Screen {
    window: Handle,
    renderer: Handle,
    thread: u64,
    video: bool,
    cursor: bool,
    fullscreen: bool,
    image: Image,
    shown: Layout,
    published: u32,
    presented: u32,
    last_present: u32,
    last_pump: u32,
    dirty: bool,
    clock: Clock,
    max_fps: i32,
    trace: bool,
}
// SAFETY: pointers are stored by value. Only the SDL owner accesses the
// renderer. The display binds its RGB565 allocation before publication
// and clears the binding before retiring the front and back allocations.
unsafe impl Send for Screen {}

#[derive(Default, Clone, Copy)]
struct Settings {
    scale: Scale,
    bars_off: bool,
}
static SCREEN: State<Option<Screen>> = State::new(None);
static OPTIONS: State<Settings> = State::new(Settings {
    scale: Scale::Sharp,
    bars_off: false,
});
fn update<R>(op: impl FnOnce(&mut Screen) -> R) -> R {
    SCREEN
        .try_with(|cell| op(cell.get_or_insert_with(Screen::default)))
        .expect("recursive screen update")
}
fn state() -> Screen {
    update(|s| *s)
}
fn settings() -> Settings {
    OPTIONS.try_with(|s| *s).expect("recursive display setting")
}
fn original() -> bool {
    player().original()
}
fn output_size(renderer: Handle) -> Pixels {
    let mut output = Pixels::default();
    // SAFETY: SDL fills the two outputs on the screen thread.
    unsafe {
        SDL_GetCurrentRenderOutputSize(renderer, &mut output.w, &mut output.h);
    }
    output
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_screen_window() -> Handle {
    state().window
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_screen_scale(name: *const c_char) -> i32 {
    if name.is_null() {
        return 0;
    }
    // SAFETY: callers pass a terminated display preference.
    let Some(scale) = Scale::named(unsafe { CStr::from_ptr(name) }) else {
        return 0;
    };
    OPTIONS
        .try_with(|s| s.scale = scale)
        .expect("recursive scale change");
    1
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_screen_bars(enabled: i32) {
    OPTIONS
        .try_with(|s| s.bars_off = enabled == 0)
        .expect("recursive bar change");
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_screen_settings")]
unsafe extern "C" fn fc_screen_settings(bars: *mut i32, fullscreen: *mut i32) -> *const c_char {
    let options = settings();
    // SAFETY: both optional outputs are writable for the call.
    if !bars.is_null() {
        unsafe { bars.write((!options.bars_off).into()) }
    }
    if !fullscreen.is_null() {
        unsafe { fullscreen.write(state().fullscreen.into()) }
    }
    options.scale.name().as_ptr()
}
#[cfg(not(feature = "module-tests"))]
pub(crate) fn filter() -> (i32, i32) {
    let choice = settings();
    (choice.scale as i32, (!choice.bars_off).into())
}
#[cfg(not(feature = "module-tests"))]
pub(crate) fn set_filter(index: i32, bars: i32) {
    OPTIONS
        .try_with(|s| {
            s.scale = Scale::ALL[index as usize];
            s.bars_off = bars == 0;
        })
        .expect("recursive scaler change");
}
#[cfg(not(feature = "module-tests"))]
pub(crate) fn scale() -> Scale {
    settings().scale
}

pub(crate) fn invalidate() {
    update(|s| s.dirty = true)
}
fn changed() {
    invalidate();
    let options = settings();
    player().settings(options.scale.name(), !options.bars_off, state().fullscreen);
}
pub(crate) fn fullscreen(enabled: bool) {
    let window = update(|s| {
        s.fullscreen = enabled;
        s.window
    });
    if !window.is_null() {
        // SAFETY: the screen owns the bound window until close.
        unsafe {
            SDL_SetWindowFullscreen(window, enabled);
        }
    }
    changed()
}
pub(crate) fn toggle() {
    if !player().toggle() {
        fullscreen(!state().fullscreen)
    }
}
pub(crate) fn next_scale() {
    if !original() {
        return;
    }
    let name = OPTIONS
        .try_with(|s| {
            s.scale = s.scale.next();
            s.scale.name()
        })
        .expect("recursive scale change");
    crate::log!("[screen] scaling: {}", name.to_string_lossy());
    changed()
}

pub(crate) fn pointer(x: f32, y: f32) -> (i32, i32) {
    let s = state();
    let mut view = s.shown;
    if view.source.w == 0 || view.source.h == 0 {
        view.source = s.image.size
    }
    let mut window = Pixels::default();
    // SAFETY: an input dispatch has a bound window and renderer.
    unsafe {
        SDL_GetWindowSize(s.window, &mut window.w, &mut window.h);
    }
    let output = output_size(s.renderer);
    view.pointer(window, output, x, y, view.source != ORIGINAL || original())
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_screen_pump"))]
pub(crate) extern "C" fn pump() {
    if !state().window.is_null() {
        // SAFETY: all event delivery runs on the window thread. A pump
        // can replace callbacks or close the screen before the poll.
        unsafe {
            let visible = player().cursor();
            if visible != state().cursor {
                if visible {
                    SDL_ShowCursor();
                } else {
                    SDL_HideCursor();
                }
                update(|s| s.cursor = visible);
            }
            window::pump(crate::input_ffi::device::dispatch, player().opening_input);
        }
    }
    player().poll();
    present::refresh(false)
}

#[cfg_attr(
    feature = "module-tests",
    unsafe(export_name = "real_screen_bind_surface")
)]
pub(crate) unsafe extern "C" fn bind(pixels: *const u8, width: i32, height: i32, pitch: i32) {
    update(|s| {
        s.image.data = pixels;
        if !pixels.is_null() {
            s.image.size = Pixels {
                w: width,
                h: height,
            };
            s.image.pitch = pitch;
        }
        s.published = s.published.wrapping_add(1)
    })
}

#[cfg_attr(
    feature = "module-tests",
    unsafe(export_name = "real_screen_publish_surface")
)]
pub(crate) unsafe extern "C" fn publish(pixels: *const u8, flip: i32) {
    update(|s| {
        s.image.data = pixels;
        s.published = s.published.wrapping_add(1)
    });
    present::publish(flip != 0)
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_screen_present"))]
pub(crate) extern "C" fn fc_screen_present() {
    present(|_| {})
}

/// A briefing paints after the current menu background. Keep the
/// overlay on the stack, scoped to this one synchronous refresh.
pub(crate) fn present(inset: impl FnOnce(Rect)) {
    let s = state();
    if s.renderer.is_null() || unsafe { SDL_GetCurrentThreadID() } == s.thread {
        present::refresh_with(true, inset)
    }
}

#[cfg(not(feature = "module-tests"))]
pub(crate) use device::desktop;
