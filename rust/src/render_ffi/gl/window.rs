//! A private core context draws HD frames. Return to SDL's context
//! before menu and software presentation, including failed startup.
use super::{Diagnostic, Renderer, api::*};
use crate::{
    render_ffi::{
        presentation::{
            backend::{Backend, Handle},
            error,
        },
        texture,
    },
    sdl_ffi::video::{Rect, SDL_GetWindowFlags, SDL_SetError},
};
use alloc::{boxed::Box, vec::Vec};
use core::{
    ffi::{CStr, c_char},
    ptr,
};

mod output;

const WINDOW_OPENGL: u64 = 2;
const MAJOR: i32 = 17;
const MINOR: i32 = 18;
const PROFILE: i32 = 20;
const CORE: i32 = 1;
const VERSION: u32 = 0x1f02;
const RENDERER: u32 = 0x1f01;

unsafe extern "C" {
    fn SDL_GL_GetCurrentWindow() -> Handle;
    fn SDL_GL_GetCurrentContext() -> Handle;
    fn SDL_GL_MakeCurrent(window: Handle, context: Handle) -> bool;
    fn SDL_GL_GetAttribute(attribute: i32, value: *mut i32) -> bool;
    fn SDL_GL_SetAttribute(attribute: i32, value: i32) -> bool;
    fn SDL_GL_CreateContext(window: Handle) -> Handle;
    fn SDL_GL_DestroyContext(context: Handle) -> bool;
    fn SDL_GL_SetSwapInterval(interval: i32) -> bool;
    fn SDL_GL_SwapWindow(window: Handle) -> bool;
    fn SDL_GL_GetProcAddress(name: *const c_char) -> Option<unsafe extern "C" fn()>;
}

#[derive(Clone, Copy)]
struct Context {
    window: Handle,
    context: Handle,
}
impl Context {
    fn current() -> Self {
        // SAFETY: SDL returns the current thread's borrowed handles.
        unsafe {
            Self {
                window: SDL_GL_GetCurrentWindow(),
                context: SDL_GL_GetCurrentContext(),
            }
        }
    }
    fn bind(self) -> bool {
        // SAFETY: the display owner retains these handles through close.
        unsafe { SDL_GL_MakeCurrent(self.window, self.context) }
    }
    fn restore(self) -> bool {
        if self.bind() {
            return true;
        }
        crate::log!("scene failed to restore SDL context: {}", error());
        false
    }
    fn detach() {
        // SAFETY: detach only the current thread's context.
        unsafe {
            SDL_GL_MakeCurrent(ptr::null_mut(), ptr::null_mut());
        }
    }
    fn finish(self) {
        if !self.restore() {
            Self::detach();
        }
    }
    fn release(self, previous: Self) {
        if previous.context == self.context {
            Self::detach();
        } else {
            previous.finish();
        }
        // SAFETY: no GL calls reference this context after release.
        unsafe {
            SDL_GL_DestroyContext(self.context);
        }
    }
    fn create(window: Handle) -> Option<Self> {
        let attributes = [MAJOR, MINOR, PROFILE];
        let version = if cfg!(target_os = "macos") {
            [4, 1, CORE]
        } else {
            [3, 3, CORE]
        };
        // SAFETY: the presentation owner opens the context synchronously
        // while the window is alive. Restore every readable SDL attribute.
        unsafe {
            let prior = attributes.map(|name| {
                let mut value = 0;
                SDL_GL_GetAttribute(name, &mut value).then_some(value)
            });
            for (name, value) in attributes.into_iter().zip(version) {
                SDL_GL_SetAttribute(name, value);
            }
            let context = SDL_GL_CreateContext(window);
            for (name, value) in attributes.into_iter().zip(prior) {
                if let Some(value) = value {
                    SDL_GL_SetAttribute(name, value);
                }
            }
            (!context.is_null()).then_some(Self { window, context })
        }
    }
}

struct Window {
    active: Context,
    previous: Context,
    reader: u32,
    renderer: Box<Renderer>,
}

impl Window {
    fn release(&mut self, bound: bool) {
        if bound {
            // SAFETY: the caller has our context current. On context loss
            // leave every name for the context owner to destroy.
            unsafe {
                (self.renderer.api.delete_framebuffers)(1, &self.reader);
            }
            self.renderer.commands.shutdown(&self.renderer.api);
        }
        self.active.release(self.previous);
    }
}
unsafe extern "C" fn begin(state: Handle) -> bool {
    // SAFETY: the presentation thread owns one begin/end pair at a time.
    let window = unsafe { &mut *state.cast::<Window>() };
    window.previous = Context::current();
    window.active.bind()
}
unsafe extern "C" fn end(state: Handle) {
    // SAFETY: the previous context is retained by the successful begin.
    unsafe {
        (*state.cast::<Window>()).previous.finish();
    }
}
unsafe extern "C" fn close(state: Handle) {
    // SAFETY: close consumes the sole handle published by open.
    let bound = unsafe { begin(state) };
    if !bound {
        crate::log!("scene failed to bind OpenGL for shutdown: {}", error());
    }
    let mut window = unsafe { Box::from_raw(state.cast::<Window>()) };
    window.release(bound);
}

fn initialize(failure: &str, cache: bool) -> Option<(u32, Box<Renderer>)> {
    // SAFETY: the calling thread has made the private context current.
    let api = unsafe {
        SDL_GL_SetSwapInterval(0);
        Api::load(|name| {
            SDL_GL_GetProcAddress(name.as_ptr()).map_or(ptr::null(), |proc| proc as *const _)
        })
    };
    let g = api.map_err(|why| crate::log!("{failure}: {why}")).ok()?;
    let mut reader = 0;
    let delete = g.delete_framebuffers;
    // SAFETY: reader is reserved for presenting or reading an image.
    unsafe {
        (g.gen_framebuffers)(1, &mut reader);
        if reader == 0 || (g.get_error)() != 0 {
            crate::log!("{failure}: cannot create scene framebuffer");
            if reader != 0 {
                delete(1, &reader);
            }
            return None;
        }
    }
    let mut diagnostic = Diagnostic::new();
    let Some(renderer) = Renderer::new(g, cache.then_some(texture::enlarge), &mut diagnostic)
    else {
        crate::log!("{failure}: {}", diagnostic.message());
        // SAFETY: initialization failed before transferring the reader.
        unsafe {
            delete(1, &reader);
        }
        return None;
    };
    Some((reader, renderer))
}

/// SAFETY: the presentation owner supplies a live SDL window or null.
pub(crate) unsafe fn open(window: Handle, w: i32, h: i32, cache: bool) -> Option<Backend> {
    let failure = if h != 0 {
        "scene fallback"
    } else {
        "live display unavailable"
    };
    // SAFETY: the window is still bound at this point in presentation setup.
    if window.is_null() || unsafe { SDL_GetWindowFlags(window) } & WINDOW_OPENGL == 0 {
        crate::log!("{failure}: window has no OpenGL surface");
        return None;
    }
    let mut slot = Vec::new();
    if slot.try_reserve_exact(1).is_err() {
        crate::log!("{failure}: out of memory");
        return None;
    }
    let previous = Context::current();
    let Some(active) = Context::create(window) else {
        crate::log!("{failure}: {}", error());
        // A temporary WGL context can leave SDL's cached binding stale.
        #[cfg(windows)]
        if !previous.context.is_null() {
            Context::detach();
        }
        previous.finish();
        return None;
    };
    let Some((reader, renderer)) = initialize(failure, cache) else {
        active.release(previous);
        return None;
    };
    let mut output = Window {
        active,
        previous,
        reader,
        renderer,
    };
    // SAFETY: driver identity strings remain valid until context deletion.
    let string = output.renderer.api.get_string;
    let (version, device) = unsafe { (string(VERSION), string(RENDERER)) };
    if version.is_null() || device.is_null() {
        crate::log!("{failure}: cannot identify OpenGL device");
        output.release(true);
        return None;
    }
    if !previous.restore() {
        output.release(false);
        return None;
    }
    // SAFETY: both non-null names are terminated by GL.
    let (version_text, device_text) = unsafe {
        (
            CStr::from_ptr(version.cast()),
            CStr::from_ptr(device.cast()),
        )
    };
    crate::log!(
        "scene OpenGL={} device={} target={w}x{h}",
        version_text.to_string_lossy(),
        device_text.to_string_lossy()
    );
    let decoded = output.renderer.scene.as_ptr().cast();
    slot.push(output);
    Some(Backend {
        state: Box::into_raw(slot.into_boxed_slice()).cast(),
        name: c"OPENGL".as_ptr(),
        device: device.cast(),
        begin: Some(begin),
        end: Some(end),
        close: Some(close),
        reset: Some(output::reset),
        drop_targets: Some(output::drop_targets),
        warm: Some(output::warm),
        prepare: Some(output::prepare),
        frame: Some(output::frame),
        image: Some(output::image),
        preview: Some(output::preview),
        decoded,
        redraw: Some(output::redraw),
        ribbon: Some(output::ribbon),
        present: Some(output::present),
        read: Some(output::read),
        setup: None,
    })
}
