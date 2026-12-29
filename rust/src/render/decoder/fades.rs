//! Where the original whole-tile sort cuts through a complete radial
//! effect, soften a proven continuous crossing. Only signed distances
//! remain in the camera for the paused comparison.
use super::{Draw, Face, Mesh, Terrain, Vertex, WEDGES, geometry::SOLID, hypot, packet, sqrt};
use crate::render::overlay::Corner;
mod fire;
pub(super) use fire::fade as fire;
#[cfg(test)]
mod tests;

#[derive(Clone, Copy, Default, PartialEq)]
struct Projected {
    xy: [f32; 2],
    world: Corner,
}
#[derive(Clone, Copy, Default, PartialEq)]
struct Edge(Projected, Projected);

impl Mesh {
    fn draw(&self, i: usize) -> Draw {
        self.draws[if self.order.is_empty() {
            i
        } else {
            usize::from(self.order[i])
        }]
    }
}
fn distance(a: Vertex, b: Vertex) -> f32 {
    hypot(a.xy[0] - b.xy[0], a.xy[1] - b.xy[1])
}
struct Ring {
    at: [usize; WEDGES],
    radius: f32,
    center: [f32; 2],
}
impl Ring {
    fn detect(mesh: &Mesh, first: usize, base: u32, scale: f32) -> Option<Self> {
        let mut at = [0; WEDGES];
        for (i, dst) in at.iter_mut().enumerate() {
            let d = mesh.draw(first + i);
            if d.count != 3
                || d.shade != SOLID
                || d.glow_packet == 0
                || d.glow_packet != base.wrapping_add(i as u32 * packet::BYTES)
            {
                return None;
            }
            *dst = d.first as usize;
        }
        let v = &mesh.vertices;
        let center = v[at[0]];
        let rim = v[at[0] + 1];
        let radius = distance(rim, center);
        if radius < 64. * scale {
            return None;
        }
        let same = |a: Vertex, b: Vertex| a.xy == b.xy && a.rgb == b.rgb;
        for (i, &j) in at.iter().enumerate() {
            let a = v[j + 1];
            let b = v[j + 2];
            if !same(v[j], center) || !same(b, v[at[(i + 1) % WEDGES] + 1]) || a.rgb != rim.rgb {
                return None;
            }
            if v[j..j + 3]
                .iter()
                .any(|q| q.shadow.surface[3] != 0. || q.shadow.ids != [0; 4])
            {
                return None;
            }
            let x = a.xy[0] - center.xy[0];
            let y = a.xy[1] - center.xy[1];
            // A regular wedge has chord 2R sin(pi/20), allowing for
            // projection rounding to integral source coordinates.
            if (hypot(x, y) - radius).abs() > 2. * scale
                || (distance(b, a) - 0.312869 * radius).abs() > 3. * scale
                || x * (b.xy[1] - center.xy[1]) <= y * (b.xy[0] - center.xy[0])
            {
                return None;
            }
        }
        Some(Self {
            at,
            radius,
            center: center.xy,
        })
    }
    fn tile(&self, face: &Face, v: &[Vertex], before: bool) -> Option<Edge> {
        if face.count != 4
            || face
                .points
                .iter()
                .any(|p| p.y != face.points[0].y || p.depth <= 0)
        {
            return None;
        }
        let p = core::array::from_fn::<_, 4, _>(|i| Projected {
            xy: v[[0, 1, 2, 5][i]].xy,
            world: face.points[i],
        });
        for i in 0..4 {
            let [mut a, mut b, c, d] = [0, 1, 2, 3].map(|j| p[(i + j) % 4]);
            let (z, w) = (a.world.depth, b.world.depth);
            let separated = |q: Projected| {
                if before {
                    q.world.depth > z.max(w)
                } else {
                    q.world.depth < z.min(w)
                }
            };
            if !separated(c) || !separated(d) {
                continue;
            }
            for h in 0..2 {
                let lo = self.center[h] - self.radius;
                let hi = self.center[h] + self.radius;
                if (a.xy[h] < lo && b.xy[h] < lo) || (a.xy[h] > hi && b.xy[h] > hi) {
                    return None;
                }
            }
            if Edge(a, b).side(self.center) < 0. {
                core::mem::swap(&mut a, &mut b);
            }
            let edge = Edge(a, b);
            let sign = if before { 1. } else { -1. };
            return (sign * edge.side(c.xy) > 0. && sign * edge.side(d.xy) > 0.).then_some(edge);
        }
        None
    }
    fn span(&self, edges: &mut [Edge], scale: f32) -> Option<(Edge, f32)> {
        let Edge(mut a, mut b) = *edges.first()?;
        for i in 1..edges.len() {
            let j = (i..edges.len()).find(|&j| edges[j].0 == b || edges[j].1 == a)?;
            if edges[j].0 == b {
                b = edges[j].1;
            } else {
                a = edges[j].0;
            }
            edges.swap(i, j);
        }
        let line = Edge(a, b);
        let x = b.xy[0] - a.xy[0];
        let y = b.xy[1] - a.xy[1];
        let length = hypot(x, y);
        if length <= 0. {
            return None;
        }
        for &Edge(c, d) in edges.iter() {
            if (d.xy[0] - c.xy[0]) * x + (d.xy[1] - c.xy[1]) * y <= 0.
                || line.side(c.xy).abs() > 2. * scale * length
                || line.side(d.xy).abs() > 2. * scale * length
            {
                return None;
            }
        }
        let across = line.side(self.center) / length;
        if across <= 0. || across >= self.radius {
            return None;
        }
        // Keep the bright centre intact and taper near a tangent.
        let band =
            (57.6 * scale).min((0.15 * self.radius).min(0.5 * across.min(self.radius - across)));
        if band < scale {
            return None;
        }
        let along = ((self.center[0] - a.xy[0]) * x + (self.center[1] - a.xy[1]) * y) / length;
        let extent = sqrt(self.radius * self.radius - (across - band) * (across - band));
        if along < extent || length - along < extent {
            return None;
        }
        Some((line, band * length))
    }
    fn crossing(
        &self,
        pass: Terrain<'_>,
        mesh: &Mesh,
        first: usize,
        scale: f32,
    ) -> Option<(Edge, f32)> {
        let mut early = [Edge::default(); 192];
        let mut common = [Edge::default(); 32];
        let (mut n, mut m) = (0, 0);
        for i in 0..mesh.draws.len() {
            let d = mesh.draw(i);
            if d.count != 6 {
                continue;
            }
            let Some(face) = pass.face(d.glow_packet) else {
                continue;
            };
            let Some(edge) = self.tile(face, &mesh.vertices[d.range()], i < first) else {
                continue;
            };
            if i < first {
                *early.get_mut(n)? = edge;
                n += 1;
            } else {
                for _ in early[..n].iter().filter(|&&other| other == edge) {
                    *common.get_mut(m)? = edge;
                    m += 1;
                }
            }
        }
        self.span(&mut common[..m], scale)
    }
}
impl Edge {
    fn side(self, [x, y]: [f32; 2]) -> f32 {
        let [a, b] = self.0.xy;
        let [c, d] = self.1.xy;
        (c - a) * (y - b) - (d - b) * (x - a)
    }
}
pub(super) fn glows(pass: Option<Terrain<'_>>, mesh: &mut Mesh, scale: f32) -> u32 {
    let Some(pass) = pass.filter(|p| p.base != 0 && !p.faces.is_empty() && scale > 0.) else {
        return 0;
    };
    let (mut tested, mut faded, mut i) = (0, 0, 0);
    while i + WEDGES <= mesh.draws.len() && tested < 8 {
        let start = mesh.draw(i);
        let va = start.glow_packet;
        let first = i;
        i += 1;
        if start.count != 3
            || va < pass.base
            || (va - pass.base) / packet::BYTES < pass.faces.len() as u32
        {
            continue;
        }
        let Some(ring) = Ring::detect(mesh, first, va, scale) else {
            continue;
        };
        tested += 1;
        i = first + WEDGES;
        if let Some((line, width)) = ring.crossing(pass, mesh, first, scale) {
            for j in ring.at {
                for v in &mut mesh.vertices[j..j + 3] {
                    v.shadow.surface[0] = line.side(v.xy) / width;
                    v.shadow.surface[3] = -1.;
                }
            }
            faded += 1;
        }
    }
    faded
}
