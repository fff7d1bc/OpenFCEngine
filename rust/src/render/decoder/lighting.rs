//! Preserve both receivers in the same camera. Pause can change which
//! surfaces are lit after all temporary world positions are gone.
use super::{CORNERS, Frame, LightWalls, Packet, Vertex, slot};
use crate::{
    render::{
        effects::Light,
        overlay::{Corner, LightPass},
    },
    terrain::CELL,
};

const LAMPS: usize = 12;
const PANELS: usize = 20;
const UNIT: u16 = 0x8000;
#[derive(Default)]
struct Cover {
    data: LightWalls,
    weights: [f32; PANELS],
    count: usize,
}
#[derive(Default)]
pub(super) struct Lighting {
    pub lamps: [[f32; 8]; LAMPS],
    rise: [f32; LAMPS],
    reach2: [f32; LAMPS],
    pub count: usize,
    pub terrain: u32,
    pub units: u32,
    cover: Cover,
}

impl Corner {
    fn world(self) -> [f32; 3] {
        [self.x as f32, self.y as f32, self.z as f32]
    }
}

// Require both endpoints of both columns. A partial tile or sloped
// panel must not close a passage that happens to share its bounds.
fn panel(p: &[Corner; 4]) -> Option<[f32; 4]> {
    let fixed_x = p.iter().all(|c| c.x == p[0].x);
    let plane = if fixed_x { p[0].x } else { p[0].z };
    let along = |c: &Corner| if fixed_x { c.z } else { c.x };
    if plane < 0 || p.iter().any(|c| c.depth <= 0 || (!fixed_x && c.z != plane)) {
        return None;
    }
    let start = p.iter().map(along).min()?;
    let low = p.iter().map(|c| c.y).min()?;
    let high = p.iter().map(|c| c.y).max()?;
    if start < 0 || low == high {
        return None;
    }
    let mut seen = 0;
    for c in p {
        let span = along(c) - start;
        if !matches!(span, 0 | CELL) || (c.y != low && c.y != high) {
            return None;
        }
        seen |= 1 << (2 * usize::from(span != 0) + usize::from(c.y == high));
    }
    (seen == 15).then_some([
        (plane as f32 + 1.) * if fixed_x { 1. } else { -1. },
        start as f32,
        low as f32,
        high as f32,
    ])
}
fn outside(value: f32, low: f32, high: f32) -> f32 {
    if value < low {
        low - value
    } else if value > high {
        value - high
    } else {
        0.
    }
}

impl Cover {
    fn add(&mut self, lamps: &[[f32; 8]], corners: &[Corner; 4], bounds: [u8; 4], indices: &[u8]) {
        let Some(rect) = panel(corners) else { return };
        let [axis, start, low, high] = rect;
        let mut hits = 0;
        let mut weight = 0.;
        for (i, p) in lamps.iter().enumerate() {
            let x = p[if axis > 0. { 0 } else { 2 }] - (axis.abs() - 1.);
            let z = p[if axis > 0. { 2 } else { 0 }] - start;
            let z = outside(z, 0., CELL as f32);
            let y = outside(p[1], low, high);
            let falloff = 1. - (x * x + y * y + z * z) * p[3];
            if falloff <= 0. || x.abs() < 32. {
                continue;
            }
            hits |= 1 << i;
            weight += falloff * falloff * (p[4] + p[5] + p[6]);
        }
        if hits == 0 {
            return;
        }
        if super::cutout(bounds, indices) {
            return;
        }
        let index = if self.count == PANELS {
            // Replace the weakest candidate, keeping earlier panels on ties.
            let i = (1..PANELS).fold(0, |best, j| {
                if self.weights[j] < self.weights[best] {
                    j
                } else {
                    best
                }
            });
            if self.weights[i] >= weight {
                return;
            }
            i
        } else {
            self.count += 1;
            self.count - 1
        };
        self.weights[index] = weight;
        self.data.panels[index] = rect;
        for i in 0..lamps.len() {
            let mask = &mut self.data.masks[i / 4][i % 4];
            let bit = 1 << index;
            *mask = if hits & (1 << i) != 0 {
                *mask as u32 | bit
            } else {
                *mask as u32 & !bit
            } as f32;
        }
    }
}

fn faces_eye(side: f32, distance: f32, normal2: f32, ny: f32, rise: f32) -> bool {
    if (distance < 0.) == (side < 0.) || distance * distance <= 256. * 256. * normal2 {
        return true;
    }
    let top = distance + ny * rise;
    rise > 0. && (top == 0. || (top < 0.) == (side < 0.))
}
fn dot(a: [f32; 3], b: [f32; 3]) -> f32 {
    a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}
impl Lighting {
    pub fn snapshot(f: &Frame<'_>) -> Self {
        let mut out = Self::default();
        let Some(pass) = f
            .lights
            .filter(|p| f.terrain.is_some() && p.count <= LAMPS as u32)
        else {
            return out;
        };
        for s in &pass.sources[..pass.count as usize] {
            if (s.kind == Light::WideGlow && f.display.aspect != 1)
                || s.reach <= 0.
                || s.reach.is_nan()
            {
                continue;
            }
            let i = out.count;
            let [x, y, z] = s.center.map(|v| v as f32);
            let [r, g, b] = s.rgb;
            out.rise[i] = s.rise;
            out.reach2[i] = s.reach * s.reach;
            // Keep the two police beacons from washing out the cockpit.
            let response = if s.kind == Light::Beacon { 0.06 } else { 0.55 };
            out.lamps[i] = [x, y, z, 1. / out.reach2[i], r, g, b, response];
            out.count += 1;
        }
        out
    }
    pub fn walls(&self) -> *const LightWalls {
        if self.cover.count == 0 {
            core::ptr::null()
        } else {
            &self.cover.data
        }
    }

    // Each half of a ramp can face a different direction. Test actual
    // triangle normals, with the original height step and plume tolerance.
    fn mask(&self, eye: [i32; 3], tri: [Corner; 3]) -> u16 {
        if tri.iter().any(|c| c.depth <= 0) {
            return 0;
        }
        let [a, b, c] = tri.map(Corner::world);
        let offset = |p: [f32; 3]| core::array::from_fn::<_, 3, _>(|i| p[i] - a[i]);
        let [ux, uy, uz] = offset(b);
        let [vx, vy, vz] = offset(c);
        let normal = [uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx];
        let side = dot(normal, offset(eye.map(|v| v as f32)));
        if side == 0. {
            return 0;
        }
        let normal2 = dot(normal, normal);
        let mut mask = 0;
        for (j, p) in self.lamps[..self.count].iter().enumerate() {
            let delta = core::array::from_fn(|i| {
                outside(p[i], a[i].min(b[i]).min(c[i]), a[i].max(b[i]).max(c[i]))
            });
            if dot(delta, delta) >= self.reach2[j] {
                continue;
            }
            let distance = dot(normal, offset([p[0], p[1], p[2]]));
            if faces_eye(side, distance, normal2, normal[1], self.rise[j]) {
                mask |= 1 << j;
            }
        }
        mask
    }

    pub fn surface(
        &mut self,
        f: &Frame<'_>,
        p: &Packet,
        dst: &mut [Vertex],
        indices: &[u8],
        n: usize,
    ) {
        let Some(camera) = f.lights else { return };
        let unit;
        let (points, tag) =
            if let Some(face) = f.terrain.as_ref().and_then(|terrain| terrain.face(p.va)) {
                if face.count != n as u32 {
                    return;
                }
                if n == 4 {
                    self.cover.add(
                        &self.lamps[..self.count],
                        &face.points,
                        dst[0].bounds,
                        indices,
                    );
                }
                (&face.points, 0)
            } else {
                let Some(recovered) = unit_points(f, camera, p, n) else {
                    return;
                };
                unit = recovered;
                (&unit, UNIT)
            };
        for (vertices, ids) in dst
            .as_chunks_mut::<3>()
            .0
            .iter_mut()
            .zip(CORNERS.as_chunks::<3>().0)
        {
            let tri = ids.map(|j| points[j]);
            let mask = self.mask(camera.eye, tri);
            if mask == 0 {
                continue;
            }
            if tag == UNIT {
                self.units += 1;
            } else {
                self.terrain += 1;
            }
            for (vertex, q) in vertices.iter_mut().zip(tri) {
                let w = 1. / q.depth as f32;
                vertex.shadow.surface = [q.x as f32 * w, q.y as f32 * w, q.z as f32 * w, w];
                vertex.lights = mask | tag;
            }
        }
    }
}
/// Undo the posed model projection using its packed Z and integer
/// reciprocal. Reconstructing the actor rest transform loses joint motion.
fn unit_points(f: &Frame<'_>, camera: &LightPass, p: &Packet, n: usize) -> Option<[Corner; 4]> {
    let pass = f.impacts?;
    let face = pass.faces.get(slot(p.va, pass.base)?)?;
    if face.unit == 0 || face.model == 0 || face.attachment != 0 {
        return None;
    }
    let center = f.display.source_extent() / 2;
    let mut out = [Corner::default(); 4];
    for (i, dst) in out[..n].iter_mut().enumerate() {
        let depth = i32::from(face.depths[i]);
        if depth <= 0 {
            return None;
        }
        let scale = 65536. / (0x10000000 / depth) as f32;
        let [x, y] = p.xy(i);
        let view = [
            (x - center) as f32 * scale,
            (960 - y) as f32 * scale,
            depth as f32,
        ];
        let mut world = camera.eye.map(|v| v as f32);
        for (value, axis) in world.iter_mut().zip(camera.basis) {
            *value += 16. * dot(view, axis);
            if !value.is_finite() || value.abs() >= 2147483648. {
                return None;
            }
        }
        let [x, y, z] = world.map(|v| v as i32);
        *dst = Corner { x, y, z, depth };
    }
    Some(out)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn flame_receivers() {
        for sign in [-1., 1.] {
            let ny = 2. * sign;
            let below = -801. * ny;
            assert!(!faces_eye(sign, below, 4., ny, 0.));
            assert!(!faces_eye(sign, below, 4., ny, 800.));
            assert!(faces_eye(sign, below, 4., ny, 801.));
            assert!(faces_eye(sign, below, 5., ny, 1024.));
            assert!(!faces_eye(sign, below, 4., 0., 1024.));
            assert!(!faces_eye(sign, below, 4., -ny, 1024.));
            assert!(!faces_eye(sign, -4096. * ny, 4., ny, 1024.));
            assert!(faces_eye(sign, -256. * ny, 4., ny, 0.));
            assert!(!faces_eye(sign, -257. * ny, 4., ny, 0.));
            assert!(faces_eye(sign, 801. * ny, 4., ny, 0.));
        }
    }
    #[test]
    fn only_complete_opaque_panels_occlude_lights() {
        let point = |x, y, z, depth| Corner { x, y, z, depth };
        let wall = [
            point(0, -CELL, CELL, 256),
            point(0, -CELL, 0, 512),
            point(0, CELL, 0, 512),
            point(0, CELL, CELL, 256),
        ];
        let t = CELL as f32;
        let bounds = [14, 20, 16, 24];
        let mut page = vec![1; 65536];
        let mut lamps = [[0., 0., 0., 1., 0., 0., 0., 0.]; LAMPS];
        lamps[0] = [t / 2., 0., 0., 1. / (t * t), 1., 0., 0., 0.5];
        let mut cover = Cover::default();
        page[24 * 256 + 16] = 0;
        cover.add(&lamps, &wall, bounds, &page);
        assert_eq!(cover.count, 0);
        page[24 * 256 + 16] = 1;
        cover.add(&lamps, &wall, bounds, &page);
        assert_eq!(cover.count, 1);
        assert_eq!(cover.data.masks[0], [1., 0., 0., 0.]);
        assert_eq!(cover.data.panels[0], [1., 0., -t, t]);
        let mut next = wall;
        next[0].y = 0;
        assert!(panel(&next).is_none());
        next[0] = next[1];
        assert!(panel(&next).is_none());
        next[0] = point(CELL, -CELL, 0, 256);
        next[3] = point(CELL, CELL, 0, 256);
        assert_eq!(panel(&next).unwrap()[0], -1.);
        for _ in 1..PANELS {
            cover.add(&lamps, &wall, bounds, &page);
        }
        lamps[11][2] = t / 4.;
        lamps[11][3] = 1. / (t * t);
        lamps[11][4] = 2.;
        cover.add(&lamps, &next, bounds, &page);
        assert_eq!(cover.count, PANELS);
        assert_eq!(cover.data.masks[2][3], 1.);
        assert_eq!(cover.data.masks[0][0] as u32, (1 << PANELS) - 2);
    }
}
