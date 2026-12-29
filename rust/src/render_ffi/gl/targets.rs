//! Two publishable images, plus an optional multisampled colour surface.
//! Reuse a target only after its size and framebuffer have been verified.
use super::api::*;
use crate::render::decoder::Stats;
use core::ptr;

#[derive(Default)]
pub(super) struct Target {
    pub texture: u32,
    pub fbo: u32,
    pub size: [i32; 2],
}

impl Target {
    pub fn bind(&mut self, g: &Api, size: [i32; 2], stats: &mut Stats) -> bool {
        // SAFETY: this context owns both names. A null pixel pointer
        // allocates storage without supplying an initial image.
        unsafe {
            if self.texture != 0 && self.size == size {
                (g.bind_framebuffer)(DRAW_FRAMEBUFFER, self.fbo);
                return true;
            }
            if self.texture == 0 {
                (g.gen_textures)(1, &mut self.texture);
            }
            if self.fbo == 0 {
                (g.gen_framebuffers)(1, &mut self.fbo);
            }
            (g.bind_texture)(TEXTURE_2D, self.texture);
            g.parameters();
            (g.tex_image_2d)(
                TEXTURE_2D,
                0,
                RGBA8 as i32,
                size[0],
                size[1],
                0,
                RGBA,
                UNSIGNED_BYTE,
                ptr::null(),
            );
            (g.bind_framebuffer)(DRAW_FRAMEBUFFER, self.fbo);
            (g.framebuffer_texture_2d)(
                DRAW_FRAMEBUFFER,
                COLOR_ATTACHMENT,
                TEXTURE_2D,
                self.texture,
                0,
            );
            let complete = (g.check_framebuffer_status)(DRAW_FRAMEBUFFER) == FRAMEBUFFER_COMPLETE;
            let error = (g.get_error)();
            self.size = [0; 2];
            if error != 0 {
                stats.refuse(0, format_args!("OpenGL error {error:04x}"));
                return false;
            }
            if !complete {
                stats.refuse(0, "framebuffer incomplete");
                return false;
            }
            self.size = size;
            true
        }
    }

    pub fn release(&mut self, g: &Api) {
        // SAFETY: the allocating context is current and the caller has
        // detached its read framebuffer.
        unsafe {
            if self.texture != 0 {
                (g.delete_textures)(1, &self.texture);
            }
            if self.fbo != 0 {
                (g.delete_framebuffers)(1, &self.fbo);
            }
        }
        *self = Self::default();
    }
}

#[derive(Default)]
pub(super) struct Samples {
    pub fbo: u32,
    pub disabled: bool,
    colour: u32,
    size: [i32; 2],
}

impl Samples {
    pub fn release(&mut self, g: &Api) {
        // SAFETY: these names belong to this context. Keep the failed
        // size recorded until the next size is requested.
        unsafe {
            if self.colour != 0 {
                (g.delete_renderbuffers)(1, &self.colour);
            }
            if self.fbo != 0 {
                (g.delete_framebuffers)(1, &self.fbo);
            }
        }
        self.colour = 0;
        self.fbo = 0;
    }

    pub fn bind(&mut self, g: &Api, size: [i32; 2]) -> bool {
        if self.disabled && self.size == size {
            return false;
        }
        self.disabled = false;
        // SAFETY: both queried parameters are scalar. Save and restore
        // the renderbuffer binding even when allocation fails.
        unsafe {
            if self.colour != 0 && self.size == size {
                (g.bind_framebuffer)(DRAW_FRAMEBUFFER, self.fbo);
                return true;
            }
            self.release(g);
            self.size = size;
            if g.integer(MAX_SAMPLES) >= 4 {
                let prior = g.integer(RENDERBUFFER_BINDING);
                (g.gen_renderbuffers)(1, &mut self.colour);
                (g.bind_renderbuffer)(RENDERBUFFER, self.colour);
                (g.renderbuffer_storage_multisample)(RENDERBUFFER, 4, RGBA8, size[0], size[1]);
                (g.bind_renderbuffer)(RENDERBUFFER, prior as u32);
                (g.gen_framebuffers)(1, &mut self.fbo);
                (g.bind_framebuffer)(DRAW_FRAMEBUFFER, self.fbo);
                (g.framebuffer_renderbuffer)(
                    DRAW_FRAMEBUFFER,
                    COLOR_ATTACHMENT,
                    RENDERBUFFER,
                    self.colour,
                );
                let complete =
                    (g.check_framebuffer_status)(DRAW_FRAMEBUFFER) == FRAMEBUFFER_COMPLETE;
                if (g.get_error)() == 0 && complete {
                    crate::log!("HD polygon smoothing 4x {}x{}", size[0], size[1]);
                    return true;
                }
                self.release(g);
            }
        }
        self.disabled = true;
        crate::log!("HD polygon smoothing unavailable, continuing without MSAA");
        false
    }
}
