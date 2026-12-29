//! Backend callbacks run between begin and end. Always reattach the
//! published texture after reading a comparison from the spare slot.
use super::{Handle, Rect, SDL_GL_SwapWindow, SDL_SetError, Window};
use crate::{
    render::{
        atlas::Page,
        camera::Camera,
        decoder::Stats,
        output::{FrameResult, PresentResult},
    },
    render_ffi::{
        decoder::Frame,
        gl::{Renderer, api::*},
    },
    sdl_ffi::video::{RGBA32, SDL_CreateSurface, SDL_DestroySurface, Surface},
};
use core::ptr;

impl Window {
    fn attach(&self, image: u32) {
        // SAFETY: the caller has bound this renderer's read framebuffer.
        unsafe {
            (self.renderer.api.framebuffer_texture_2d)(
                READ_FRAMEBUFFER,
                COLOR_ATTACHMENT,
                TEXTURE_2D,
                image,
                0,
            );
        }
    }
    fn size(&self) -> [i32; 2] {
        let commands = &self.renderer.commands;
        commands.targets[commands.published].size
    }
}

pub(super) unsafe extern "C" fn reset(state: Handle) {
    // SAFETY: the presentation owner relinquished both cameras.
    unsafe {
        (*state.cast::<Window>()).renderer.reset();
    }
}

pub(super) unsafe extern "C" fn drop_targets(state: Handle) {
    // SAFETY: detach the reader while all texture names are still live.
    unsafe {
        let window = &mut *state.cast::<Window>();
        let bind = window.renderer.api.bind_framebuffer;
        bind(READ_FRAMEBUFFER, window.reader);
        window.attach(0);
        bind(READ_FRAMEBUFFER, 0);
        window.renderer.commands.drop_targets(&window.renderer.api);
    }
}

pub(super) unsafe extern "C" fn warm(state: Handle, mode: i32, look: i32) -> i32 {
    // SAFETY: warmup has exclusive use of the current context.
    let renderer = unsafe { &mut *(*state.cast::<Window>()).renderer };
    renderer.commands.warm(&renderer.api, mode, look)
}

pub(super) unsafe extern "C" fn prepare(
    state: Handle,
    mode: i32,
    pages: *const Page,
    out: *mut Stats,
) {
    let mut stats = Stats::default();
    // SAFETY: the scene retains the entire page table until return.
    unsafe {
        (*state.cast::<Window>())
            .renderer
            .prepare(mode, pages, &mut stats);
        out.write(stats);
    }
}

pub(super) unsafe extern "C" fn frame(
    state: Handle,
    input: *const Frame,
    out: *mut Stats,
) -> FrameResult {
    let mut stats = Stats::default();
    // SAFETY: the owner lends the live frame until the decoder has
    // consumed it, and supplies a separate writable result.
    unsafe {
        let window = &mut *state.cast::<Window>();
        let mut result = window.renderer.frame(input, &mut stats);
        if result == FrameResult::Complete {
            let g = &window.renderer.api;
            (g.bind_framebuffer)(READ_FRAMEBUFFER, window.reader);
            window.attach(window.renderer.image());
            let status = (g.check_framebuffer_status)(READ_FRAMEBUFFER);
            (g.bind_framebuffer)(READ_FRAMEBUFFER, 0);
            if (g.get_error)() != 0 || status != FRAMEBUFFER_COMPLETE {
                stats.refuse(0, "incomplete scene attachment");
                result = FrameResult::Failed;
            }
        }
        out.write(stats);
        result
    }
}

pub(super) unsafe extern "C" fn image(state: Handle) -> u32 {
    // SAFETY: the name remains live until a target is replaced.
    unsafe { (*state.cast::<Window>()).renderer.image() }
}

pub(super) unsafe extern "C" fn preview(
    state: Handle,
    look: i32,
    mode: i32,
    out: *mut Stats,
) -> u32 {
    if out.is_null() {
        return 0;
    }
    let mut stats = Stats::default();
    // SAFETY: the output is independent of the retained camera pair.
    unsafe {
        let image = (*state.cast::<Window>())
            .renderer
            .preview(look, mode, &mut stats);
        out.write(stats);
        image
    }
}

pub(super) unsafe extern "C" fn redraw(
    state: Handle,
    main: *const Camera,
    left: *const Camera,
    out: *mut Stats,
) -> u32 {
    let mut stats = Stats::default();
    // SAFETY: the replay or paused camera owner holds both complete
    // snapshots until this pass returns. The left view is optional.
    unsafe {
        let renderer = &mut *(*state.cast::<Window>()).renderer;
        let main = main.as_ref().and_then(|v| Renderer::eye(v, None));
        let other = left.as_ref().and_then(|v| Renderer::eye(v, None));
        let success = main.is_some_and(|eye| {
            (left.is_null() || other.is_some())
                && renderer
                    .commands
                    .draw(&renderer.api, eye, other, &mut stats, !out.is_null())
        });
        if !out.is_null() {
            out.write(stats);
        }
        if success {
            renderer.commands.targets[1 - renderer.commands.published].texture
        } else {
            0
        }
    }
}

pub(super) unsafe extern "C" fn ribbon(
    state: Handle,
    surface: *const Surface,
    x: i32,
    bottom: i32,
) -> bool {
    // SAFETY: the label owner supplies a live packed RGBA surface, and
    // the upload is bounded by the current published texture.
    unsafe {
        let window = &*state.cast::<Window>();
        let label = &*surface;
        let [w, h] = window.size();
        if x < 0 || bottom < 0 || label.w > w - x || label.h > h - bottom {
            return SDL_SetError(c"label outside scene".as_ptr());
        }
        let g = &window.renderer.api;
        (g.bind_texture)(TEXTURE_2D, window.renderer.image());
        (g.tex_sub_image_2d)(
            TEXTURE_2D,
            0,
            x,
            bottom,
            label.w,
            label.h,
            RGBA,
            UNSIGNED_BYTE,
            label.pixels,
        );
        (g.bind_texture)(TEXTURE_2D, 0);
        (g.get_error)() == 0 || SDL_SetError(c"OpenGL label upload failed".as_ptr())
    }
}

pub(super) unsafe extern "C" fn present(state: Handle, dst: *const Rect) -> PresentResult {
    const LINEAR: u32 = 0x2601;
    // SAFETY: blit the live image at its own size, including after a
    // larger comparison. The rectangle comes from the owner's window.
    unsafe {
        let window = &*state.cast::<Window>();
        let target = &*dst;
        let [w, h] = window.size();
        let g = &window.renderer.api;
        (g.bind_framebuffer)(DRAW_FRAMEBUFFER, 0);
        (g.bind_framebuffer)(READ_FRAMEBUFFER, window.reader);
        (g.disable)(SCISSOR);
        (g.clear_color)(0., 0., 0., 1.);
        (g.clear)(COLOR_BUFFER_BIT);
        (g.blit_framebuffer)(
            0,
            0,
            w,
            h,
            target.x,
            target.y,
            target.x + target.w,
            target.y + target.h,
            COLOR_BUFFER_BIT,
            LINEAR,
        );
        (g.bind_framebuffer)(READ_FRAMEBUFFER, 0);
        let result = PresentResult::gl((g.get_error)(), || SDL_GL_SwapWindow(window.active.window));
        if result == PresentResult::Failed {
            crate::log!("scene blit failed, reverting to software");
        }
        result
    }
}

pub(super) unsafe extern "C" fn read(state: Handle, image: u32) -> *mut Surface {
    if image == 0 {
        return ptr::null_mut();
    }
    // SAFETY: the caller owns this output slot. SDL allocates the
    // matching RGBA square and takes no ownership of GL resources.
    unsafe {
        let window = &*state.cast::<Window>();
        let renderer = &window.renderer;
        let Some(target) = renderer
            .commands
            .targets
            .iter()
            .find(|t| t.texture == image)
        else {
            return ptr::null_mut();
        };
        let [w, h] = target.size;
        let mut surface = ptr::null_mut();
        let g = &renderer.api;
        (g.bind_framebuffer)(READ_FRAMEBUFFER, window.reader);
        window.attach(image);
        if (g.check_framebuffer_status)(READ_FRAMEBUFFER) == FRAMEBUFFER_COMPLETE {
            surface = SDL_CreateSurface(w, h, RGBA32);
            if !surface.is_null() {
                (g.read_pixels)(0, 0, w, h, RGBA, UNSIGNED_BYTE, (*surface).pixels);
            }
        }
        window.attach(renderer.image());
        (g.bind_framebuffer)(READ_FRAMEBUFFER, 0);
        if (g.get_error)() != 0 {
            SDL_DestroySurface(surface);
            return ptr::null_mut();
        }
        surface
    }
}
