//! Preserve the caller's framebuffer, viewport, sampling and blend state.
//! The caller can be the desktop compositor or an offscreen probe.
use super::api::*;

pub(super) const UNITS: usize = 3;
const CAPS: [u32; 8] = [
    BLEND,
    DEPTH,
    CULL,
    SCISSOR,
    DITHER,
    STENCIL,
    SRGB,
    RASTER_DISCARD,
];
const BLENDING: [u32; 6] = [
    BLEND_SRC_RGB,
    BLEND_DST_RGB,
    BLEND_SRC_ALPHA,
    BLEND_DST_ALPHA,
    BLEND_EQ_RGB,
    BLEND_EQ_ALPHA,
];
const UNPACK: [u32; 4] = [
    UNPACK_ALIGNMENT,
    UNPACK_ROW_LENGTH,
    UNPACK_SKIP_ROWS,
    UNPACK_SKIP_PIXELS,
];

struct State {
    framebuffers: [u32; 2],
    viewport: [i32; 4],
    scissor: [i32; 4],
    clear: [f32; 4],
    mask: [u8; 4],
    program: u32,
    array: u32,
    buffer: u32,
    active: u32,
    bindings: [[u32; 2]; UNITS],
    enabled: [bool; 8],
    blend: [u32; 6],
    unpack: [i32; 4],
}
impl Api {
    /// Only scalar parameters can be queried through this entry.
    pub(super) unsafe fn integer(&self, parameter: u32) -> i32 {
        let mut v = 0;
        // SAFETY: the caller checked the parameter's scalar width.
        unsafe { (self.get_integer)(parameter, &mut v) }
        v
    }

    pub(super) fn scoped<T>(&self, draw: impl FnOnce() -> T) -> T {
        let saved = State::capture(self);
        let result = draw();
        saved.restore(self);
        result
    }

    pub(super) fn enable_if(&self, cap: u32, enabled: bool) {
        // SAFETY: flags refer to the current context and take no pointers.
        unsafe {
            if enabled {
                (self.enable)(cap)
            } else {
                (self.disable)(cap)
            }
        }
    }

    pub(super) fn reset_caps(&self) {
        for cap in CAPS {
            self.enable_if(cap, false);
        }
        // SAFETY: enable writes to all colour channels in the current context.
        unsafe { (self.color_mask)(1, 1, 1, 1) }
    }

    pub(super) fn unpack_tightly(&self) {
        // SAFETY: these names all select integer unpack settings.
        unsafe {
            for (name, value) in UNPACK.into_iter().zip([1, 0, 0, 0]) {
                (self.pixel_store)(name, value);
            }
        }
    }

    pub(super) fn blend(&self, mode: i32) {
        self.enable_if(BLEND, mode != 0);
        if mode == 0 {
            return;
        }
        let equation = if mode == 3 {
            FUNC_REVERSE_SUBTRACT
        } else {
            FUNC_ADD
        };
        let (src, dst) = if mode == 1 {
            (SRC_ALPHA, INV_SRC_ALPHA)
        } else {
            (ONE, ONE)
        };
        // SAFETY: all modes preserve the alpha channel.
        unsafe {
            (self.blend_equation_separate)(equation, FUNC_ADD);
            (self.blend_func_separate)(src, dst, ZERO, ONE);
        }
    }
}

impl State {
    fn capture(g: &Api) -> Self {
        let (mut viewport, mut scissor, mut clear, mut mask) = ([0; 4], [0; 4], [0.; 4], [0; 4]);
        // SAFETY: each output has the type and size required by its
        // parameter. The texture and sampler queries use each active unit.
        unsafe {
            let name = |parameter| g.integer(parameter) as u32;
            let framebuffers = [DRAW_FRAMEBUFFER_BINDING, READ_FRAMEBUFFER_BINDING].map(name);
            (g.get_integer)(VIEWPORT, viewport.as_mut_ptr());
            (g.get_integer)(SCISSOR_BOX, scissor.as_mut_ptr());
            (g.get_float)(CLEAR_COLOR, clear.as_mut_ptr());
            (g.get_boolean)(COLOR_WRITEMASK, mask.as_mut_ptr());
            Self {
                framebuffers,
                viewport,
                scissor,
                clear,
                mask,
                program: name(CURRENT_PROGRAM),
                array: name(VERTEX_ARRAY_BINDING),
                buffer: name(ARRAY_BUFFER_BINDING),
                active: name(ACTIVE_TEXTURE),
                bindings: core::array::from_fn(|i| {
                    (g.active_texture)(TEXTURE0 + i as u32);
                    [name(TEXTURE_BINDING_2D), name(SAMPLER_BINDING)]
                }),
                enabled: CAPS.map(|cap| (g.is_enabled)(cap) != 0),
                blend: BLENDING.map(name),
                unpack: UNPACK.map(|parameter| g.integer(parameter)),
            }
        }
    }
    fn restore(self, g: &Api) {
        // SAFETY: these values and names came from this context on entry.
        unsafe {
            (g.bind_framebuffer)(DRAW_FRAMEBUFFER, self.framebuffers[0]);
            (g.bind_framebuffer)(READ_FRAMEBUFFER, self.framebuffers[1]);
            let [x, y, w, h] = self.viewport;
            (g.viewport)(x, y, w, h);
            let [x, y, w, h] = self.scissor;
            (g.scissor)(x, y, w, h);
            let [red, green, blue, alpha] = self.clear;
            (g.clear_color)(red, green, blue, alpha);
            let [red, green, blue, alpha] = self.mask;
            (g.color_mask)(red, green, blue, alpha);
            (g.use_program)(self.program);
            (g.bind_vertex_array)(self.array);
            (g.bind_buffer)(ARRAY_BUFFER, self.buffer);
            for (i, [texture, sampler]) in self.bindings.into_iter().enumerate() {
                (g.active_texture)(TEXTURE0 + i as u32);
                (g.bind_texture)(TEXTURE_2D, texture);
                (g.bind_sampler)(i as u32, sampler);
            }
            (g.active_texture)(self.active);
            for (cap, on) in CAPS.into_iter().zip(self.enabled) {
                g.enable_if(cap, on);
            }
            let [src, dst, src_alpha, dst_alpha, rgb, alpha] = self.blend;
            (g.blend_func_separate)(src, dst, src_alpha, dst_alpha);
            (g.blend_equation_separate)(rgb, alpha);
            for (name, value) in UNPACK.into_iter().zip(self.unpack) {
                (g.pixel_store)(name, value);
            }
        }
    }
}
