//! Preserve the admitted lights first, then travelling pulses, visible
//! flame samples and finally a spread of the brightest electrical arcs.
use super::{CELL, Records, Vec3};
use crate::{
    camera::{VIEW, View},
    render::effects::Light,
};

const LIMIT: usize = 12;
const TILE: f32 = CELL as f32;
const HALF_TILE2: f32 = 0.25 * TILE * TILE;

fn distance2(a: Vec3, b: Vec3) -> f32 {
    let [x, y, z] = core::array::from_fn(|i| a[i] as f32 - b[i] as f32);
    x * x + y * y + z * z
}

#[derive(Clone, Copy, Debug, PartialEq)]
#[repr(C)]
pub(in crate::render) struct Source {
    pub(in crate::render) center: Vec3,
    pub(in crate::render) reach: f32,
    pub(in crate::render) rgb: [f32; 3],
    pub(in crate::render) rise: f32,
    pub(in crate::render) kind: Light,
}
impl Source {
    const EMPTY: Self = Self {
        center: [0; 3],
        reach: 0.,
        rgb: [0.; 3],
        rise: 0.,
        kind: Light::Flash,
    };

    fn new(kind: Light, center: Vec3, extent: i32, colour: u32) -> Option<Self> {
        let [_, red, green, blue] = colour.to_le_bytes();
        if red.max(green).max(blue) < 4 {
            return None;
        }
        let mut rgb = [red, green, blue].map(|v| f32::from(v) / 127.);
        let mut rise = 0.;
        let (reach, gain) = match kind {
            Light::Flash => {
                rgb[1] *= 0.62;
                rgb[2] *= 0.22;
                (1.85 * TILE, 3.)
            }
            Light::Beacon => (1.7 * TILE, 2.4),
            Light::Trail => {
                rise = extent as f32;
                (1.65 * TILE, 2.3)
            }
            Light::Flame => (2.25 * TILE, 1.65),
            Light::Burn => {
                if extent <= 0 {
                    return None;
                }
                rgb[1] *= 0.46;
                rgb[2] *= 0.10;
                (2.1 * TILE + (extent as f32 * 2.).min(1.2 * TILE), 4.4)
            }
            Light::Glow | Light::WideGlow => {
                if extent <= 0 {
                    return None;
                }
                ((0.75 * TILE + 1.35 * extent as f32).min(3.75 * TILE), 2.6)
            }
            Light::Laser => (1.5 * TILE, 1.35),
            Light::Electric => (1.85 * TILE, 1.4),
        };
        Some(Self {
            kind,
            center,
            reach,
            rgb: rgb.map(|v| v * gain),
            rise,
        })
    }

    fn weight(self) -> f32 {
        self.reach * (self.rgb[0] + self.rgb[1] + self.rgb[2])
    }
    fn fire(self) -> bool {
        matches!(self.kind, Light::Flame | Light::Burn)
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct LightPass {
    pub(in crate::render) eye: Vec3,
    pub count: u32,
    pub(in crate::render) sources: [Source; LIMIT],
    pub(in crate::render) basis: [[f32; 3]; 3],
}
impl LightPass {
    #[cfg(all(not(test), not(feature = "module-tests")))]
    pub(crate) fn samples(&self) -> impl Iterator<Item = (usize, Vec3, f32, [f32; 3])> + '_ {
        self.sources[..self.count as usize]
            .iter()
            .map(|s| (s.kind as usize, s.center, s.reach, s.rgb))
    }
    const EMPTY: Self = Self {
        eye: [0; 3],
        count: 0,
        sources: [Source::EMPTY; LIMIT],
        basis: [[0.; 3]; 3],
    };

    fn visible(&self) -> &[Source] {
        &self.sources[..self.count as usize]
    }
    fn full(&self) -> bool {
        self.count as usize == LIMIT
    }
    fn add(&mut self, source: Source) {
        self.sources[self.count as usize] = source;
        self.count += 1;
    }

    fn record(&mut self, source: Source) {
        let mut weakest = None;
        let weight = source.weight();
        for (i, current) in self.visible().iter().enumerate() {
            let distance = distance2(source.center, current.center);
            // A crossing tracer keeps its slot. A nearby trail already
            // covers the nozzle, even when a leaf would be brighter.
            if source.fire() && !current.fire() {
                if source.kind == Light::Flame
                    && current.kind == Light::Trail
                    && distance < HALF_TILE2
                {
                    return;
                }
                continue;
            }
            let spacing = match (source.kind, current.kind) {
                (Light::Flame, Light::Flame) => 0.9 * TILE,
                (Light::Burn, Light::Burn) => 0.75 * TILE,
                _ => 1024.,
            };
            if distance < spacing * spacing {
                if current.weight() < weight {
                    self.sources[i] = source;
                }
                return;
            }
            let score = current.weight();
            if weakest.is_none_or(|(_, prior)| score < prior) {
                weakest = Some((i, score));
            }
        }
        if !self.full() {
            self.add(source);
        } else if let Some((index, score)) = weakest
            && weight > score
        {
            self.sources[index] = source;
        }
    }

    fn camera(&mut self, r: Records<'_>) -> Option<&Self> {
        if self.count == 0 || r.u32(VIEW) == 0 {
            return None;
        }
        self.eye = core::array::from_fn(|axis| View::eye_component(r, axis as u32) as i32);
        self.basis = View::rotation(r).map(|axis| axis.map(|v| v as f32 / 65536.));
        Some(self)
    }
}

pub(super) struct Queue {
    pass: LightPass,
    shots: LightPass,
    arcs: [Source; 4 * LIMIT],
    count: usize,
}
impl Queue {
    pub(super) const fn new() -> Self {
        Self {
            pass: LightPass::EMPTY,
            shots: LightPass::EMPTY,
            arcs: [Source::EMPTY; 4 * LIMIT],
            count: 0,
        }
    }
    pub(super) fn clear(&mut self) {
        self.pass.count = 0;
        self.shots.count = 0;
        self.count = 0;
    }
    pub(super) fn emit(&mut self, kind: Light, position: Vec3, extent: i32, colour: u32) {
        let Some(source) = Source::new(kind, position, extent, colour) else {
            return;
        };
        match kind {
            Light::Laser => self.shots.record(source),
            Light::Electric => {
                for arc in &mut self.arcs[..self.count] {
                    if distance2(source.center, arc.center) < HALF_TILE2 {
                        if source.weight() > arc.weight() {
                            *arc = source;
                        }
                        return;
                    }
                }
                if self.count < self.arcs.len() {
                    self.arcs[self.count] = source;
                    self.count += 1;
                }
            }
            _ => self.pass.record(source),
        }
    }

    pub(super) fn pulses(&mut self) {
        for &shot in self.shots.visible() {
            if self.pass.full() {
                break;
            }
            if self
                .pass
                .visible()
                .iter()
                .all(|other| distance2(shot.center, other.center) >= 1024. * 1024.)
            {
                self.pass.add(shot);
            }
        }
        self.shots.count = 0;
    }

    // The first arc gets an equal span everywhere. Subsequent choices
    // use the distance to the nearest already selected arc.
    fn spread(&mut self) {
        let first = self.pass.count as usize;
        while self.count != 0 && !self.pass.full() {
            let (mut best, mut score) = (0, 0.);
            for (i, &arc) in self.arcs[..self.count].iter().enumerate() {
                let span = self.pass.visible()[first..]
                    .iter()
                    .fold(256. * TILE * TILE, |span, taken| {
                        span.min(distance2(arc.center, taken.center))
                    });
                if span < TILE * TILE {
                    continue;
                }
                let value = span * arc.weight();
                if value > score {
                    best = i;
                    score = value;
                }
            }
            if score == 0. {
                break;
            }
            self.pass.add(self.arcs[best]);
            self.count -= 1;
            self.arcs[best] = self.arcs[self.count];
        }
        self.count = 0;
    }

    pub(super) fn finish(&mut self, r: Records<'_>) -> Option<&LightPass> {
        self.spread();
        self.pass.camera(r)
    }
}

#[cfg(test)]
mod tests;
