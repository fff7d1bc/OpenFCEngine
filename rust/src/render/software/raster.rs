//! Triangle fans. Each side can start a second edge on the middle
//! vertex's row. Only the left edge carries texture and light values.
use super::{
    material::Raster,
    pixels::{Rgb, Target},
};
mod rows;

#[derive(Clone, Copy, Default)]
pub(super) struct Vertex {
    pub x: i16,
    pub y: i16,
    pub level: u16,
    pub rgb: [u16; 3],
    pub u: f32,
    pub v: f32,
}

const U: usize = 0;
const V: usize = 1;
const LEVEL: usize = 2;
const RED: usize = 3;
const GREEN: usize = 4;
const BLUE: usize = 5;
const LANES: usize = 6;
type Attributes = [u32; LANES];

impl Vertex {
    fn channels(self) -> [f64; LANES] {
        let [red, green, blue] = self.rgb.map(|n| f64::from(n as i16));
        [
            f64::from(self.u),
            f64::from(self.v),
            f64::from(self.level as i16),
            red,
            green,
            blue,
        ]
    }
}

// Invalid conversions and INT_MIN have the same guest bit pattern.
// Horizontal derivatives truncate. Edges and clipping round ties to even.
fn truncate(value: f64) -> u32 {
    if value > -2147483648.0 && value < 2147483648.0 {
        value as i32 as u32
    } else {
        0x80000000
    }
}

fn nearest(value: f64) -> u32 {
    let n = truncate(value);
    if n == 0x80000000 {
        return n;
    }
    let distance = (value - f64::from(n as i32)).abs();
    if distance < 0.5 || (distance == 0.5 && n & 1 == 0) {
        n
    } else if value < 0.0 {
        n.wrapping_sub(1)
    } else {
        n.wrapping_add(1)
    }
}

fn advance(a: &mut Attributes, step: Attributes, distance: f64) {
    for (n, slope) in a.iter_mut().zip(step) {
        *n = n.wrapping_add(nearest(f64::from(slope as i32) * distance));
    }
}

/// All six horizontal derivatives share the reciprocal of twice the
/// triangle's signed area. Only light channels need the 8-bit shift.
fn derivatives(top: Vertex, left: Vertex, right: Vertex) -> Attributes {
    let dy_left = f64::from(left.y) - f64::from(top.y);
    let dy_right = f64::from(right.y) - f64::from(top.y);
    let area = (f64::from(right.x) - f64::from(top.x)) * dy_left
        - (f64::from(left.x) - f64::from(top.x)) * dy_right;
    if area == 0.0 {
        return [0x80000000; LANES];
    }
    let inverse = 1.0 / area;
    let [origin, l, r] = [top, left, right].map(Vertex::channels);
    core::array::from_fn(|i| {
        let product = (r[i] - origin[i]) * dy_left - (l[i] - origin[i]) * dy_right;
        let scale = if i < LEVEL { inverse } else { inverse * 256.0 };
        truncate(product * scale)
    })
}

#[derive(Default)]
struct Edge {
    x: f64,
    slope: f32,
    rows: i32,
    start: Attributes,
    step: Attributes,
}

fn segment(a: Vertex, b: Vertex, left: bool) -> Edge {
    let mut edge = Edge {
        x: f64::from(a.x),
        rows: i32::from(b.y) - i32::from(a.y),
        ..Edge::default()
    };
    let dx = f64::from(b.x) - edge.x;
    // Store both slopes in single precision. The left slope uses a
    // shared reciprocal while the right slope divides directly.
    if !left {
        edge.slope = (dx / f64::from(edge.rows)) as f32;
        return edge;
    }
    let inverse = 1.0 / f64::from(edge.rows);
    edge.slope = (dx * inverse) as f32;
    let from = a.channels();
    let to = b.channels();
    for i in 0..LANES {
        if i < LEVEL {
            edge.start[i] = nearest(from[i]);
            edge.step[i] = nearest((to[i] - from[i]) * inverse);
        } else {
            // Initial light keeps sixteen bits. Rates use only the low byte.
            edge.start[i] = u32::from(from[i] as i16 as u16) << 8;
            let delta = i32::from(to[i] as i16 as u8) - i32::from(from[i] as i16 as u8);
            edge.step[i] = nearest(f64::from(delta) * 256.0 * inverse);
        }
    }
    edge
}

struct Side {
    current: Option<Edge>,
    next: Option<Edge>,
}
impl Side {
    fn new(top: Vertex, first: Vertex, second: Vertex, left: bool, mut skip: i32) -> Self {
        let mut edges = [(top, first), (first, second)]
            .into_iter()
            .filter_map(|(a, b)| {
                if b.y <= a.y {
                    return None;
                }
                let mut edge = segment(a, b, left);
                if edge.rows <= skip {
                    skip -= edge.rows;
                    return None;
                }
                if skip > 0 {
                    edge.x += f64::from(skip) * f64::from(edge.slope);
                    edge.rows -= skip;
                    if left {
                        advance(&mut edge.start, edge.step, f64::from(skip));
                    }
                    skip = 0;
                }
                Some(edge)
            });
        Self {
            current: edges.next(),
            next: edges.next(),
        }
    }
    fn step(&mut self, left: bool) {
        let Some(edge) = &mut self.current else {
            return;
        };
        edge.rows -= 1;
        if edge.rows == 0 {
            self.current = self.next.take();
            return;
        }
        edge.x += f64::from(edge.slope);
        if left {
            for (n, s) in edge.start.iter_mut().zip(edge.step) {
                *n = n.wrapping_add(s);
            }
        }
    }
}

struct Material {
    mode: Raster,
    tint: Option<Rgb>,
    dx: Attributes,
}

pub(crate) fn top_index([a, b, c]: [i32; 3]) -> usize {
    if c < a.min(b) { 2 } else { usize::from(b < a) }
}

fn triangle(t: &Target<'_>, m: &mut Material, v: [Vertex; 3]) {
    let first = top_index(v.map(|p| i32::from(p.y)));
    let (top, l, r) = (v[first], v[(first + 1) % 3], v[(first + 2) % 3]);
    let y = i32::from(top.y);
    if y >= t.height || (top.y == l.y && top.y == r.y) {
        return;
    }
    let skip = (-y).max(0);
    let mut left = Side::new(top, l, r, true, skip);
    let mut right = Side::new(top, r, l, false, skip);
    m.dx = derivatives(top, l, r);
    for row in y + skip..t.height {
        let (Some(a), Some(b)) = (&left.current, &right.current) else {
            break;
        };
        let x = nearest(a.x) as i32;
        let start = x.max(0);
        let end = (nearest(b.x) as i32).min(t.width);
        if start < end {
            let mut sample = a.start;
            // Plain textures sample one pixel beyond the left edge. Other
            // materials make this correction only when clipped on the left.
            if x < 0 || m.mode == Raster::Texture {
                advance(&mut sample, m.dx, f64::from(start) + 1.0 - a.x);
            }
            rows::draw(t, m, t.address(start, row), (end - start) as u32, sample);
        }
        left.step(true);
        right.step(false);
    }
}

pub(super) fn draw(t: &Target<'_>, mode: Raster, vertices: &[Vertex]) {
    if vertices.len() < 3 {
        return;
    }
    let first = vertices[0];
    let (mut left, mut top) = (first.x, first.y);
    let (mut right, mut bottom) = (left, top);
    for v in &vertices[1..] {
        left = left.min(v.x);
        right = right.max(v.x);
        top = top.min(v.y);
        bottom = bottom.max(v.y);
    }
    if left == right
        || top == bottom
        || right < 0
        || bottom < 0
        || i32::from(left) > t.width
        || i32::from(top) > t.height
    {
        return;
    }
    let tint = match mode {
        Raster::TintAdd => Some(first.rgb.map(|n| u32::from(n & 31))),
        Raster::TintSubtract => Some(first.rgb.map(|n| u32::from(n & 63))),
        _ => None,
    };
    let mut material = Material {
        mode,
        tint,
        dx: [0; LANES],
    };
    for pair in vertices[1..].windows(2) {
        triangle(t, &mut material, [first, pair[0], pair[1]]);
    }
}

#[cfg(test)]
mod tests;
