//! SDL GPU plans. The per-view clip, uniform data and draw runs depend
//! only on a complete borrowed camera. No device handle crosses this layer.
use super::{
    camera::{Draw, LightWalls, Presentation, View},
    decoder::Stats,
};
use crate::profile::settings::{BARRIERS, GLOW};

#[cfg(test)]
mod tests;

pub const BLENDS: usize = 4;
const REPLACED_FAN: u8 = 255;

#[repr(C)]
pub struct Lighting {
    casters: [[f32; 8]; 96],
    lamps: [[f32; 8]; 12],
    walls: LightWalls,
}
#[repr(C)]
pub struct Material {
    pub shade: i32,
    pub alpha: f32,
    pub detail: i32,
    filter: i32,
    shadows: i32,
    lights: i32,
    surfaces: i32,
    pub midtones: f32,
}
const _: () = {
    assert!(size_of::<Lighting>() == 239 * 16);
    assert!(size_of::<Material>() == 32);
    // scene_gpu.c binds lights as USHORT2. The second component is tail
    // padding, so the vertex shader may only use lights.x.
    assert!(
        core::mem::offset_of!(super::camera::Vertex, lights) + size_of::<[u16; 2]>()
            == size_of::<super::camera::Vertex>()
    );
};

pub struct Pass<'a> {
    pub view: View<'a>,
    pub format: Presentation,
    resolve: usize,
}
impl<'a> Pass<'a> {
    pub fn new(view: View<'a>, format: Presentation, aa: bool, stats: &mut Stats) -> Self {
        let v = view.info;
        if format.details & GLOW != 0 {
            stats.soft_glows = stats.soft_glows.wrapping_add(v.soft_glows)
        }
        let receivers = format.receivers();
        if receivers != 0 {
            stats.light_sources = stats.light_sources.wrapping_add(v.lamp_count);
            stats.lit_faces = stats.lit_faces.wrapping_add(v.lit_faces(receivers));
        }
        Self {
            view,
            format,
            resolve: view.resolve_at(format, aa),
        }
    }
    pub fn lighting(&self) -> Lighting {
        let mut block = Lighting {
            casters: [[0.; 8]; 96],
            lamps: [[0.; 8]; 12],
            walls: LightWalls::default(),
        };
        block.casters[..self.view.casters.len()].copy_from_slice(self.view.casters);
        block.lamps[..self.view.lamps.len()].copy_from_slice(self.view.lamps);
        if self.format.details & BARRIERS != 0
            && let Some(walls) = self.view.walls
        {
            block.walls = *walls
        }
        block
    }
    fn shadows(&self) -> bool {
        self.format.surface_shadows != 0 && !self.view.casters.is_empty()
    }
    pub fn material(&self) -> Material {
        Material {
            shade: -1,
            alpha: 0.,
            detail: 0,
            filter: (self.format.smooth_textures != 0).into(),
            shadows: self.shadows().into(),
            lights: self.format.lighting(self.view.info),
            surfaces: self.format.surface_flags(),
            midtones: 0.,
        }
    }
    pub fn runs(&self, aa: bool) -> Runs<'a> {
        let range = if aa {
            0..self.resolve
        } else {
            self.resolve..self.view.draws.len()
        };
        Runs {
            view: self.view,
            range,
            replace: self.shadows(),
            aa,
        }
    }
}

pub struct Run<'a> {
    pub draw: &'a Draw,
    pub vertices: u32,
    pub packets: u32,
    pub interleaved: u32,
}
pub struct Runs<'a> {
    view: View<'a>,
    range: core::ops::Range<usize>,
    replace: bool,
    aa: bool,
}
impl Runs<'_> {
    fn hidden(&self, d: &Draw) -> bool {
        self.replace
            && self
                .view
                .vertices
                .get(d.first as usize)
                .is_some_and(|v| v.shadow.ids[0] == REPLACED_FAN)
    }
}
impl<'a> Iterator for Runs<'a> {
    type Item = Run<'a>;
    fn next(&mut self) -> Option<Self::Item> {
        let d = loop {
            let d = self.view.draw(self.range.next()?);
            if !self.hidden(d) {
                break d;
            }
        };
        let mut run = Run {
            draw: d,
            vertices: d.count,
            packets: 1,
            interleaved: u32::from(self.aa && d.polygon == 0),
        };
        // Never reorder to batch. Blending needs consecutive vertices
        // in corrected paint order, with exactly the same draw state.
        while !self.range.is_empty() {
            let other = self.view.draw(self.range.start);
            if other.first != d.first + run.vertices
                || d.shade != other.shade
                || d.blend != other.blend
                || d.hud != other.hud
                || d.alpha != other.alpha
                || d.world_texture != other.world_texture
                || (d.shade != 0 && d.tex != other.tex)
                || self.hidden(other)
            {
                break;
            }
            run.vertices += other.count;
            run.packets += 1;
            run.interleaved += u32::from(self.aa && other.polygon == 0);
            self.range.start += 1;
        }
        Some(run)
    }
}

/// A driver named explicitly overrides the earlier automatic GPU switch.
/// An unavailable choice still allows the OpenGL fallback.
#[cfg(not(feature = "module-tests"))]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Driver {
    OpenGl,
    Embedded,
    Unavailable,
}

#[cfg(not(feature = "module-tests"))]
pub fn select(embedded: Option<&[u8]>, choice: &[u8], automatic: bool) -> Driver {
    if choice.is_empty() || choice.eq_ignore_ascii_case(b"auto") {
        if embedded.is_some() && automatic {
            Driver::Embedded
        } else {
            Driver::OpenGl
        }
    } else if choice.eq_ignore_ascii_case(b"opengl") {
        Driver::OpenGl
    } else if embedded.is_some_and(|driver| choice.eq_ignore_ascii_case(driver)) {
        Driver::Embedded
    } else {
        Driver::Unavailable
    }
}
