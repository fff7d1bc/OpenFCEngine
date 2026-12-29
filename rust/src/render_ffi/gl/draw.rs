//! Execute the decoder's paint order. Each camera keeps its own binding
//! history and multisample boundary, even when both share one target.
use super::{
    Commands,
    api::*,
    program::{self, Program},
    state::UNITS,
};
use crate::{
    profile::settings,
    render::{
        atlas::scale::factor,
        camera::{Presentation, View},
        decoder::Stats,
    },
};

#[derive(Clone, Copy)]
pub(super) struct Eye<'a> {
    pub view: View<'a>,
    pub style: Presentation,
}

impl Program {
    fn set_lighting(self, g: &Api, eye: Eye<'_>, s: &mut Stats) {
        let Eye { view: v, style: f } = eye;
        let casting = f.surface_shadows != 0 && !v.casters.is_empty();
        // SAFETY: the decoder bounds uniform counts. Each source and
        // caster supplies two adjacent vec4 values in this camera.
        unsafe {
            (g.uniform_1i)(self.shadow, i32::from(casting));
            if self.surface >= 0 {
                (g.uniform_1i)(self.surface, f.surface_flags());
                if f.details & settings::GLOW != 0 {
                    s.soft_glows += v.info.soft_glows;
                }
            }
            if self.lighting >= 0 {
                let lighting = f.lighting(v.info);
                (g.uniform_1i)(self.lighting, lighting);
                if lighting != 0 {
                    (g.uniform_4fv)(
                        self.lamps,
                        (2 * v.lamps.len()) as i32,
                        v.lamps.as_ptr().cast(),
                    );
                    if lighting & 4 != 0
                        && let Some(walls) = v.walls
                    {
                        (g.uniform_4fv)(
                            self.panels,
                            walls.panels.len() as i32,
                            walls.panels.as_ptr().cast(),
                        );
                        (g.uniform_4fv)(
                            self.cover,
                            walls.masks.len() as i32,
                            walls.masks.as_ptr().cast(),
                        );
                    }
                    s.light_sources += v.info.lamp_count;
                    s.lit_faces += v.info.lit_faces(lighting);
                }
            }
            if casting {
                (g.uniform_4fv)(
                    self.casters,
                    (2 * v.casters.len()) as i32,
                    v.casters.as_ptr().cast(),
                );
            }
        }
    }
}

impl Commands {
    fn program(&mut self, g: &Api, f: Presentation, s: &mut Stats) -> Program {
        let flags = |details| program::flags(f.texture_mode, f.smooth_textures, details);
        if let Some(p) = self.programs.get(g, flags(f.details), None) {
            return p;
        }
        s.missing_details |= (f.details & !settings::BRIGHTNESS) as u32;
        s.art_failures += 1;
        self.programs
            .get(g, flags(0), None)
            .unwrap_or(self.programs.0[0])
    }

    fn draw_eye(&mut self, g: &Api, eye: Eye<'_>, left: bool, s: &mut Stats, resolve: u32) {
        let Eye { view: v, style: f } = eye;
        let p = self.program(g, f, s);
        let full = f.viewport();
        let [x, _, width, height] = full;
        let clip = f.clip();
        let clipped = f.view != 0 || f.aspect == 0;
        let casting = f.surface_shadows != 0 && !v.casters.is_empty();
        let mut coverage = false;
        // SAFETY: the current context owns the program and vertex buffer.
        // BufferData copies the complete camera span synchronously.
        unsafe {
            (g.viewport)(x, 0, width, height);
            if clipped {
                (g.enable)(SCISSOR);
                (g.scissor)(clip[0], clip[1], clip[2], clip[3]);
            }
            if resolve != 0 {
                coverage = (g.is_enabled)(MULTISAMPLE) != 0;
            }
            (g.use_program)(p.id);
            (g.uniform_2f)(p.viewport, width as f32, height as f32);
            (g.bind_vertex_array)(self.vao);
            (g.bind_buffer)(ARRAY_BUFFER, self.vbo);
            (g.buffer_data)(
                ARRAY_BUFFER,
                size_of_val(v.vertices) as isize,
                v.vertices.as_ptr().cast(),
                STREAM_DRAW,
            );
        }
        self.images.refresh(g, left, &v, s);
        p.set_lighting(g, eye, s);
        self.images.indexed(g, left, v.textures.first());
        let mut last_texture = 0;
        let mut last_art = 0;
        if p.art >= 0 {
            last_art = self.images.initial_art(f.texture_mode);
            g.bind_unit(2, last_art);
        }
        let (mut last_hud, mut last_detail, mut last_shade, mut last_blend) = (3, -1, -1, -1);
        let (mut last_alpha, mut last_midtones) = (-1., -1.);
        let end = v.resolve_at(f, resolve != 0);
        // SAFETY: draw and texture indices come from the validated
        // camera spans. Names and uniform locations stay live for the pass.
        unsafe {
            for i in 0..=v.draws.len() {
                if resolve != 0 && i == end {
                    // Resolve after the last polygon. Text and any sharp
                    // tail now land on the single-sample destination.
                    (g.disable)(SCISSOR);
                    (g.bind_framebuffer)(READ_FRAMEBUFFER, self.samples.fbo);
                    (g.bind_framebuffer)(DRAW_FRAMEBUFFER, resolve);
                    (g.blit_framebuffer)(
                        x,
                        0,
                        x + width,
                        height,
                        x,
                        0,
                        x + width,
                        height,
                        COLOR_BUFFER_BIT,
                        NEAREST,
                    );
                    if clipped {
                        (g.enable)(SCISSOR);
                    }
                }
                if i == v.draws.len() {
                    break;
                }
                let d = v.draw(i);
                if casting && v.vertices[d.first as usize].shadow.ids[0] == u8::MAX {
                    continue;
                }
                if d.shade != last_shade {
                    (g.uniform_1i)(p.shade, d.shade);
                    last_shade = d.shade;
                }
                let multisample = f.antialias != 0 && d.polygon != 0;
                if resolve != 0 && coverage != multisample {
                    coverage = multisample;
                    g.enable_if(MULTISAMPLE, coverage);
                }
                if last_hud != d.hud {
                    last_hud = d.hud;
                    let (seam, shift) = f.hud(d.hud);
                    if f.view != 0 && clip[2] != width {
                        let [x, y, w, h] = if seam { full } else { clip };
                        (g.scissor)(x, y, w, h);
                    }
                    (g.uniform_1f)(p.hud, shift);
                }
                let mut detail = 0;
                if f.texture_mode != 0 && p.detail >= 0 && d.world_texture != 0 {
                    let t = &v.textures[d.tex as usize];
                    if let Some(name) = self.images.prepared(t, f.texture_mode) {
                        if last_art != name {
                            g.bind_unit(2, name);
                            last_art = name;
                        }
                        detail = factor(f.texture_mode) as i32;
                        s.art_draws += 1;
                    } else if !t.original.is_null() {
                        s.art_deferred += 1;
                    }
                }
                if detail != last_detail {
                    (g.uniform_1i)(p.detail, detail);
                    last_detail = detail;
                }
                if d.shade != 0 && last_texture != d.tex {
                    last_texture = d.tex;
                    self.images
                        .indexed(g, left, Some(&v.textures[d.tex as usize]));
                }
                if d.alpha != last_alpha {
                    (g.uniform_1f)(p.alpha, d.alpha);
                    last_alpha = d.alpha;
                }
                let midtones = if d.world_texture != 0 {
                    f.midtones()
                } else {
                    0.
                };
                if midtones != last_midtones {
                    (g.uniform_1f)(p.midtones, midtones);
                    last_midtones = midtones;
                }
                if last_blend != d.blend {
                    g.blend(d.blend);
                    last_blend = d.blend;
                }
                (g.draw_arrays)(TRIANGLES, d.first as i32, d.count as i32);
            }
        }
    }

    pub(super) fn draw(
        &mut self,
        g: &Api,
        main: Eye<'_>,
        left: Option<Eye<'_>>,
        s: &mut Stats,
        preview: bool,
    ) -> bool {
        g.scoped(|| {
            let f = main.style;
            g.reset_caps();
            // SAFETY: this pass owns all three bound sampling units.
            unsafe {
                for i in 0..UNITS as u32 {
                    (g.active_texture)(TEXTURE0 + i);
                    (g.bind_sampler)(i, 0);
                }
                g.unpack_tightly();
                (g.active_texture)(TEXTURE0);
            }
            let target = &mut self.targets[1 - self.published];
            let size = [f.width, f.height];
            if !target.bind(g, size, s) {
                return false;
            }
            let smooth = f.antialias != 0 || left.is_some_and(|eye| eye.style.antialias != 0);
            let aa = smooth && self.samples.bind(g, size);
            s.msaa = u32::from(aa);
            // SAFETY: a failed optional allocation leaves the verified
            // single-sample destination available. Preserve coverage mode.
            unsafe {
                if smooth && !aa {
                    (g.bind_framebuffer)(DRAW_FRAMEBUFFER, target.fbo);
                }
                if !smooth {
                    self.samples.release(g);
                }
                let prior = aa && (g.is_enabled)(MULTISAMPLE) != 0;
                let [r, green, b, a] = f.clear_rgba.map(|channel| f32::from(channel) / 255.);
                (g.clear_color)(r, green, b, a);
                (g.clear)(COLOR_BUFFER_BIT);
                if preview
                    && (f.texture_mode != 0 || left.is_some_and(|eye| eye.style.texture_mode != 0))
                {
                    // A required framebuffer error cannot be consumed by
                    // optional art reconstruction.
                    let error = (g.get_error)();
                    if error != 0 {
                        s.refuse(0, format_args!("OpenGL error {error:04x}"));
                        return false;
                    }
                    if let Some(l) = left {
                        self.images
                            .preview(g, &l.view, Some(&main.view), l.style.texture_mode, s);
                    }
                    self.images.preview(g, &main.view, None, f.texture_mode, s);
                }
                let resolve = if aa { target.fbo } else { 0 };
                if let Some(l) = left {
                    self.draw_eye(g, l, true, s, resolve);
                    if aa {
                        (g.bind_framebuffer)(DRAW_FRAMEBUFFER, self.samples.fbo);
                    }
                }
                self.draw_eye(g, main, false, s, resolve);
                if aa {
                    g.enable_if(MULTISAMPLE, prior);
                    (g.disable)(SCISSOR);
                }
                let error = (g.get_error)();
                if error != 0 {
                    self.images.invalidate();
                    s.refuse(0, format_args!("OpenGL error {error:04x}"));
                    return false;
                }
            }
            true
        })
    }
}
