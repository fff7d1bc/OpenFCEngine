//! Some drivers defer compilation until the first draw with a particular
//! blend equation, program and sample count. Exercise one scratch pixel
//! before the mission starts, leaving both scene targets untouched.
use super::{Commands, api::*, program, state::UNITS};
use crate::{
    profile::settings,
    render::{atlas::scale::factor, camera::Vertex},
};

impl Commands {
    pub(super) fn warm(&mut self, g: &Api, mode: i32, look: i32) -> i32 {
        if !(0..5).contains(&mode) {
            return -1;
        }
        let flags = program::flags(mode, look & settings::SMOOTH, look & settings::MATERIALS);
        // SAFETY: MAX_SAMPLES is a scalar context limit.
        let aa = look & settings::AA != 0
            && !self.samples.disabled
            && unsafe { g.integer(MAX_SAMPLES) >= 4 };
        let enlarged = factor(mode) > 1;
        // A tactical map uses the original program, even alongside a
        // smoothed second view. HUD draws always use the resolved target.
        let map = self.prime(g, 0, false, false);
        let pair = if aa && flags != 0 {
            self.prime(g, 0, false, true)
        } else {
            0
        };
        let scene = if flags != 0 || aa {
            self.prime(g, flags, enlarged, aa)
        } else {
            0
        };
        let hud = if aa {
            self.prime(g, flags, enlarged, false)
        } else {
            0
        };
        let counts = [map, pair, scene, hud];
        if counts.contains(&-1) {
            -1
        } else {
            counts.iter().sum()
        }
    }

    fn prime(&mut self, g: &Api, flags: usize, enlarged: bool, aa: bool) -> i32 {
        let bit = 1 << (2 * usize::from(enlarged) + usize::from(aa));
        if self.programs.0[flags].primed & bit != 0 {
            return 0;
        }
        let draws = g.scoped(|| {
            let (mut fbo, mut colour) = (0, 0);
            // SAFETY: generated names are local to this pass and only
            // deleted after the last draw. Restore the caller on every path.
            unsafe {
                let enabled = (g.is_enabled)(MULTISAMPLE) != 0;
                let rb = g.integer(RENDERBUFFER_BINDING);
                let mut count = -1;
                if let Some(p) = self.programs.get(g, flags, None) {
                    (g.gen_renderbuffers)(1, &mut colour);
                    (g.gen_framebuffers)(1, &mut fbo);
                    if colour != 0 && fbo != 0 {
                        (g.bind_renderbuffer)(RENDERBUFFER, colour);
                        (g.renderbuffer_storage_multisample)(
                            RENDERBUFFER,
                            if aa { 4 } else { 0 },
                            RGBA8,
                            1,
                            1,
                        );
                        (g.bind_framebuffer)(DRAW_FRAMEBUFFER, fbo);
                        (g.framebuffer_renderbuffer)(
                            DRAW_FRAMEBUFFER,
                            COLOR_ATTACHMENT,
                            RENDERBUFFER,
                            colour,
                        );
                        if (g.check_framebuffer_status)(DRAW_FRAMEBUFFER) == FRAMEBUFFER_COMPLETE {
                            count = self.exercise(g, p, enlarged, aa);
                        }
                    }
                }
                if (g.get_error)() != 0 {
                    count = -1;
                }
                if fbo != 0 {
                    (g.delete_framebuffers)(1, &fbo);
                }
                if colour != 0 {
                    (g.delete_renderbuffers)(1, &colour);
                }
                (g.bind_renderbuffer)(RENDERBUFFER, rb as u32);
                g.enable_if(MULTISAMPLE, enabled);
                count
            }
        });
        if draws >= 0 {
            self.programs.0[flags].primed |= bit;
        }
        draws
    }

    fn exercise(&self, g: &Api, p: program::Program, enlarged: bool, aa: bool) -> i32 {
        g.reset_caps();
        let triangle = [[0., 0.], [3., 0.], [0., 3.]].map(|xy| Vertex {
            xy,
            ..Vertex::default()
        });
        // SAFETY: all state belongs to this renderer. BufferData copies
        // the complete scratch triangle while it is still on the stack.
        unsafe {
            (g.viewport)(0, 0, 1, 1);
            for unit in 0..UNITS as u32 {
                (g.bind_sampler)(unit, 0);
            }
            self.images.indexed(g, false, None);
            g.bind_unit(2, self.images.standby[1 + usize::from(enlarged)]);
            (g.bind_vertex_array)(self.vao);
            (g.bind_buffer)(ARRAY_BUFFER, self.vbo);
            (g.buffer_data)(
                ARRAY_BUFFER,
                size_of_val(&triangle) as isize,
                triangle.as_ptr().cast(),
                STREAM_DRAW,
            );
            (g.use_program)(p.id);
            (g.uniform_2f)(p.viewport, 1., 1.);
            (g.uniform_1f)(p.hud, 0.);
            (g.uniform_1i)(p.shade, 0);
            (g.uniform_1i)(p.shadow, 0);
            (g.uniform_1f)(p.alpha, 1.);
            (g.uniform_1f)(p.midtones, 0.);
            for coverage in 0..=u32::from(aa) {
                g.enable_if(MULTISAMPLE, coverage != 0);
                for blend in 0..4 {
                    g.blend(blend);
                    (g.draw_arrays)(TRIANGLES, 0, 3);
                }
            }
        }
        (1 + i32::from(aa)) * 4
    }
}
