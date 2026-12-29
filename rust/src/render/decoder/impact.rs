//! A flash can sort between two panels of one flat model. Resolve the
//! depth at the centre, then restore only the portions lost to late
//! panels, immediately after each. Retain the original intervening draws.
use super::{
    Draw, Impacts, MAX_DRAWS, MAX_VERTICES, Mesh, Vertex,
    geometry::{ADD, MASKED_ADD, SOLID},
    packet, slot, sqrt64,
    visibility::{Point, area, intersection, inverse_z},
};
use crate::render::wide::{Flash, Surface};

const LIMIT: usize = 32;
#[derive(Clone, Copy)]
struct Panel<'a> {
    face: &'a Surface,
    xy: [Point; 4],
    position: usize,
    n: usize,
}
#[derive(Clone, Copy)]
struct Fan {
    position: usize,
    first: usize,
    wedges: usize,
}
fn xy(v: Vertex) -> Point {
    v.xy.map(f64::from)
}

impl Panel<'_> {
    fn triangle(&self, i: usize) -> [Point; 3] {
        [self.xy[0], self.xy[i], self.xy[i + 1]]
    }
    fn key(&self, center: Point) -> f64 {
        for i in 1..self.n - 1 {
            let [a, b, c] = self.triangle(i);
            let signed = area(a, b, c);
            if signed == 0.
                || signed * area(a, b, center) < 0.
                || signed * area(b, c, center) < 0.
                || signed * area(c, a, center) < 0.
            {
                continue;
            }
            let inv = inverse_z([a, b, c], center, self.face.depths, i, signed);
            if inv > 0. {
                return 1. / inv - f64::from(self.face.bias);
            }
        }
        f64::MAX
    }

    fn straight(&self, i: usize, k: usize, b: &Self, j: usize, scale: f32) -> bool {
        let (p, mid, q) = (self.xy[i], self.xy[k], b.xy[j]);
        let x = q[0] - p[0];
        let y = q[1] - p[1];
        let length2 = x * x + y * y;
        if length2 == 0. {
            return false;
        }
        let t = ((mid[0] - p[0]) * x + (mid[1] - p[1]) * y) / length2;
        if t <= 0. || t >= 1. || area(p, q, mid).abs() > f64::from(2. * scale) * sqrt64(length2) {
            return false;
        }
        let inv = (1. - t) / f64::from(self.face.depths[i]) + t / f64::from(b.face.depths[j]);
        (1. / inv - f64::from(self.face.depths[k])).abs() <= 2.
    }
    // Reject building corners. Both outer edges must continue straight
    // through the shared edge, in projection and in camera depth.
    fn joins(&self, b: &Self, scale: f32) -> bool {
        if self.face.model != b.face.model || self.face.bias != b.face.bias {
            return false;
        }
        let same =
            |i: usize, j: usize| self.xy[i] == b.xy[j] && self.face.depths[i] == b.face.depths[j];
        for i in 0..4 {
            for j in 0..4 {
                if same(i, (j + 1) % 4) && same((i + 1) % 4, j) {
                    return self.straight((i + 3) % 4, i, b, (j + 2) % 4, scale)
                        && self.straight((i + 2) % 4, (i + 1) % 4, b, (j + 3) % 4, scale);
                }
            }
        }
        false
    }
    fn fragment(&self, flash: &Flash) -> bool {
        flash.attachment != 0
            && self.face.attachment == flash.attachment
            && self.face.depths[..self.n]
                .iter()
                .all(|&z| z > 0 && i32::from(z) >= flash.front)
    }
}

impl Mesh {
    fn ordered(&self, at: usize) -> Draw {
        self.draws[self.order[at] as usize]
    }
    fn panel<'a>(&self, pass: &'a Impacts, at: usize) -> Option<Panel<'a>> {
        let d = self.ordered(at);
        if !matches!(d.count, 3 | 6) || d.world_texture == 0 || d.blend != 0 {
            return None;
        }
        let face = pass.faces.get(slot(d.glow_packet, pass.base)?)?;
        if face.attachment == 0 && (face.model == 0 || d.count != 6) {
            return None;
        }
        let n = if d.count == 3 { 3 } else { 4 };
        let vertices = &self.vertices[d.range()];
        let mut points = [[0.; 2]; 4];
        for (pt, i) in points[..n].iter_mut().zip([0, 1, 2, 5]) {
            *pt = xy(vertices[i]);
        }
        let signed = area(points[0], points[1], points[2]);
        // A folded or edge-on quad could cover one sample twice.
        if signed == 0.
            || (n == 4
                && (1..4).any(|i| {
                    signed * area(points[i], points[(i + 1) % 4], points[(i + 2) % 4]) <= 0.
                }))
        {
            return None;
        }
        Some(Panel {
            face,
            xy: points,
            position: at,
            n,
        })
    }
    fn fan(&self, flash: &Flash) -> Option<Fan> {
        let wedges = flash.wedges as usize;
        if !(4..=32).contains(&wedges) || flash.first == 0 {
            return None;
        }
        let position =
            (0..self.draws.len()).find(|&i| self.ordered(i).glow_packet == flash.first)?;
        if position + wedges > self.draws.len() {
            return None;
        }
        let first = self.ordered(position).first as usize;
        let v = self.vertices.get(first..first + 3 * wedges)?;
        if v[0].rgb == [0.; 3] {
            return None;
        }
        for j in 0..wedges {
            let d = self.ordered(position + j);
            let w = &v[3 * j..3 * j + 3];
            let next = &v[3 * ((j + 1) % wedges)..];
            if d.count != 3
                || d.shade != SOLID
                || d.blend != ADD
                || d.glow_packet != flash.first.wrapping_add(j as u32 * packet::BYTES)
                || d.first as usize != first + 3 * j
                || w[0].xy != v[0].xy
                || w[0].rgb != v[0].rgb
                || w[1].rgb != [0.; 3]
                || w[2].rgb != [0.; 3]
                || w[2].xy != next[1].xy
                || w.iter().any(|a| a.shadow.surface[3] != 0.)
            {
                return None;
            }
        }
        Some(Fan {
            position,
            first,
            wedges,
        })
    }
    /// Test an overlap or append its clipped triangles. Colour follows
    /// the wedge, while the mask interpolates the receiver UVs.
    fn clip(&mut self, p: Panel<'_>, fan: Fan, emit: bool) -> Option<bool> {
        let first = self.vertices.len();
        for j in 0..fan.wedges {
            let id = fan.first + 3 * j;
            let [a, b, c] = [0, 1, 2].map(|i| xy(self.vertices[id + i]));
            let signed = area(a, b, c);
            if signed == 0. {
                return None;
            }
            for i in 1..p.n - 1 {
                let [r, s, t] = p.triangle(i);
                let sign = area(r, s, t);
                if sign == 0. {
                    return None;
                }
                let mut hit = [[0.; 2]; 8];
                let points = intersection(&mut hit, [a, b, c], [r, s, t], sign);
                if points.is_empty() {
                    continue;
                }
                if !emit {
                    return Some(true);
                }
                if self.vertices.len() + 3 * (points.len() - 2) > MAX_VERTICES {
                    return None;
                }
                let src = self.ordered(p.position).first as usize + 3 * (i - 1);
                let [u, v, w] = [0, 1, 2].map(|at| self.vertices[src + at].uv);
                for k in 2..points.len() {
                    for &pt in &[points[0], points[k - 1], points[k]] {
                        let amount = (area(b, c, pt) / signed).clamp(0., 1.) as f32;
                        let du = area(t, r, pt) / sign;
                        let dv = area(r, s, pt) / sign;
                        let uv = core::array::from_fn(|h| {
                            (f64::from(u[h])
                                + du * f64::from(v[h] - u[h])
                                + dv * f64::from(w[h] - u[h])) as f32
                        });
                        self.vertices.push(Vertex {
                            xy: pt.map(|x| x as f32),
                            rgb: self.vertices[id].rgb.map(|x| x * amount),
                            uv,
                            ..Vertex::default()
                        });
                    }
                }
            }
        }
        Some(self.vertices.len() > first)
    }
    fn joined<'a>(
        &mut self,
        pass: &'a Impacts,
        fan: Fan,
        scale: f32,
        anchor: Panel<'a>,
        late: &mut [Option<Panel<'a>>],
    ) -> Option<usize> {
        let mut panels = [anchor; LIMIT];
        let mut count = 0;
        for i in 0..self.draws.len() {
            let Some(p) = self.panel(pass, i) else {
                continue;
            };
            if p.face.model != anchor.face.model || !self.clip(p, fan, false)? {
                continue;
            }
            *panels.get_mut(count)? = p;
            count += 1;
        }
        let start = panels[..count]
            .iter()
            .position(|p| p.position == anchor.position)?;
        panels.swap(start, 0);
        let mut joined = 1;
        let mut i = 0;
        while i < joined {
            let next = joined;
            for j in next..count {
                if panels[i].joins(&panels[j], scale) {
                    panels.swap(j, joined);
                    joined += 1;
                }
            }
            i += 1;
        }
        if !panels[..joined].iter().any(|p| p.position < fan.position) {
            return None;
        }
        let mut n = 0;
        for &p in panels[..joined]
            .iter()
            .filter(|p| p.position > fan.position)
        {
            late[n] = Some(p);
            n += 1;
        }
        Some(n)
    }
    fn restore(&mut self, pass: &Impacts, flash: &Flash, scale: f32) {
        let Some(fan) = self.fan(flash) else { return };
        let mut late = [None; 2 * LIMIT];
        let mut count = 0;
        let mut anchor = None;
        let mut key = f64::MAX;
        for i in 0..self.draws.len() {
            let Some(p) = self.panel(pass, i) else {
                continue;
            };
            if p.face.attachment != 0 {
                if count > LIMIT
                    || i <= fan.position
                    || !p.fragment(flash)
                    || self.clip(p, fan, false) != Some(true)
                {
                    continue;
                }
                if count < LIMIT {
                    late[count] = Some(p);
                }
                count += 1;
            } else {
                let z = p.key(xy(self.vertices[fan.first]));
                if z < key {
                    key = z;
                    anchor = Some(p);
                }
            }
        }
        // A large breakup cannot crowd out the intact panels.
        if count > LIMIT {
            count = 0;
        }
        if let Some(face) = anchor.filter(|_| f64::from(flash.key) < key) {
            count += self
                .joined(pass, fan, scale, face, &mut late[count..])
                .unwrap_or(0);
        }
        if count == 0 || self.draws.len() + count > MAX_DRAWS {
            return;
        }
        let (nd, nv) = (self.draws.len(), self.vertices.len());
        let mut after = [0; 2 * LIMIT];
        // Append transactionally. Until every affected face fits, order
        // still identifies the original draws and rollback only truncates.
        for (i, p) in late[..count].iter().flatten().enumerate() {
            let first = self.vertices.len();
            if self.clip(*p, fan, true) != Some(true) {
                self.draws.truncate(nd);
                self.vertices.truncate(nv);
                return;
            }
            after[i] = p.position + 1;
            self.draws.push(Draw {
                first: first as u32,
                count: (self.vertices.len() - first) as u32,
                tex: self.ordered(p.position).tex,
                shade: MASKED_ADD,
                blend: ADD,
                alpha: 1.,
                polygon: 1,
                ..Draw::default()
            });
        }
        for i in 0..count {
            let at = after[i] + after[..i].iter().filter(|&&v| v <= after[i]).count();
            self.order.insert(at, (nd + i) as u16);
        }
    }
    pub(super) fn impact(&mut self, pass: &Impacts, scale: f32) {
        if pass.base == 0 || pass.count as usize > pass.flashes.len() || scale <= 0. {
            return;
        }
        let count = self.draws.len();
        let initial = self.order.is_empty();
        if initial {
            self.order.extend(0..count as u16);
        }
        for flash in &pass.flashes[..pass.count as usize] {
            self.restore(pass, flash, scale);
        }
        if initial && count == self.draws.len() {
            self.order.clear();
        }
    }
}
