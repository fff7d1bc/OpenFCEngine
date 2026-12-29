//! Synthetic input for --probe. Do not tag these events as virtual
//! controller input. A window probe exercises the physical-input path.
use super::{Event, KEY_DOWN, KEY_UP, MOTION, MOUSE_DOWN, MOUSE_UP, WHEEL, controller};
use crate::{
    render::output::{Pixels, probe_pointer},
    sdl_ffi::{
        video::{SDL_GetRenderOutputSize, SDL_GetRenderer, SDL_GetWindowID, SDL_GetWindowSize},
        window,
    },
    session::schedule::{self, scan_code},
};

fn pointer(state: u32, scan: u32) -> (f32, f32) {
    let win = window::current();
    let mut size = Pixels { w: 1280, h: 960 };
    let mut output = Pixels::default();
    if !win.is_null() {
        // SAFETY: this is the current SDL window on its event thread.
        unsafe {
            SDL_GetWindowSize(win, &mut size.w, &mut size.h);
            let renderer = SDL_GetRenderer(win);
            if !renderer.is_null()
                && !SDL_GetRenderOutputSize(renderer, &mut output.w, &mut output.h)
            {
                output = Pixels::default();
            }
        }
    }
    if output.w < 1 || output.h < 1 {
        output = Pixels {
            w: size.w.max(1),
            h: size.h.max(1),
        };
    }
    let (x, y) = probe_pointer(size, output, state as i32, scan as i32);
    if size.w != 1280 || size.h != 960 {
        crate::log!("probe pointer window={}x{} at={x},{y}", size.w, size.h);
    }
    (x, y)
}

pub(crate) fn push(command: schedule::Event, last: &mut (f32, f32)) -> Result<(), i32> {
    let schedule::Event {
        key, state, scan, ..
    } = command;
    let window = window::current();
    // SAFETY: use the window ID only for the current queue operation.
    let id = if window.is_null() {
        0
    } else {
        unsafe { SDL_GetWindowID(window) }
    };
    let pressed = state != 0;
    let mut e = Event { space: [0; 16] };
    match key {
        0x10b => {
            e.header.kind = WHEEL;
            e.wheel.window = id;
            let step = if pressed { 1 } else { -1 };
            e.wheel.integer_y = step;
            e.wheel.y = step as f32;
        }
        0x100 => {
            e.header.kind = MOTION;
            e.motion.window = id;
            *last = pointer(state, scan);
            e.motion.x = last.0;
            e.motion.y = last.1;
        }
        1 => {
            e.header.kind = if pressed { MOUSE_DOWN } else { MOUSE_UP };
            e.button.window = id;
            e.button.button = 1;
            e.button.down = pressed.into();
            e.button.x = last.0;
            e.button.y = last.1;
        }
        _ => {
            let Some(scan) = scan_code(key) else {
                return Err(64);
            };
            e.header.kind = if pressed { KEY_DOWN } else { KEY_UP };
            e.key.window = id;
            e.key.scan = scan.0;
            e.key.down = pressed.into();
            // SAFETY: the schedule accepts a bounded list of physical keys.
            e.key.key = unsafe { controller::SDL_GetKeyFromScancode(scan.0, 0, false) };
        }
    }
    e.push().then_some(()).ok_or(73)
}
