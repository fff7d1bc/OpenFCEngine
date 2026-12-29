//! Correct only pairs whose order is unambiguous over their entire
//! overlap. A HUD shift can change in pause and acts as a hard barrier.
use super::{Occlusion, Vertex, slot};
use crate::render::{overlay::Tag, wide::SIGN};
use alloc::vec::Vec;
const WALL: u8 = 1;
const LEDGE: u8 = 2;
const DECK: u8 = 3;
const HUD: u8 = 5;
const MOVING: usize = 256;

pub(super) type Point = [f64; 2];
type Triangle = [Point; 3];
pub(super) fn area(a: Point, b: Point, c: Point) -> f64 {
    (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
}
pub(super) fn inverse_z([a, b, c]: Triangle, p: Point, z: [i16; 4], k: usize, signed: f64) -> f64 {
    (area(b, c, p) / z[0] as f64 + area(c, a, p) / z[k] as f64 + area(a, b, p) / z[k + 1] as f64)
        / signed
}
/// Clip triangle A to triangle B. Shared edges alone impose no order.
pub(super) fn intersection(
    out: &mut [Point; 8],
    a: Triangle,
    b: Triangle,
    orientation: f64,
) -> &[Point] {
    let sign = orientation.signum();
    let mut tmp = [[0.; 2]; 8];
    let (mut src, mut dst) = (&mut tmp, &mut *out);
    src[..3].copy_from_slice(&a);
    let mut n = 3;
    for i in 0..3 {
        let (x, y) = (b[i], b[(i + 1) % 3]);
        let mut p = src[n - 1];
        let mut d = sign * area(x, y, p);
        let mut m = 0;
        for &q in &src[..n] {
            let e = sign * area(x, y, q);
            if (d < 0. && e > 0.) || (d > 0. && e < 0.) {
                let t = d / (d - e);
                dst[m] = core::array::from_fn(|j| p[j] + t * (q[j] - p[j]));
                m += 1;
            }
            if e >= 0. {
                dst[m] = q;
                m += 1;
            }
            p = q;
            d = e;
        }
        if m < 3 {
            return &[];
        }
        n = m;
        core::mem::swap(&mut src, &mut dst);
    }
    let sum: f64 = (2..n).map(|i| area(out[0], out[i - 1], out[i])).sum();
    if sum.abs() > 1e-6 { &out[..n] } else { &[] }
}

#[derive(Clone, Copy, PartialEq)]
enum Relation {
    Separate,
    Nearer,
    Farther,
    Keep,
}
use Relation::*;
pub(super) struct Surface {
    xy: [[f32; 2]; 4],
    lo: [f32; 2],
    hi: [f32; 2],
    n: usize,
    tag: Tag,
}
impl Surface {
    pub fn record(
        depth: &Occlusion,
        va: u32,
        points: &[Vertex],
        hud: bool,
        eligible: bool,
    ) -> Self {
        let n = points.len();
        let mut result = Self {
            xy: [[0.; 2]; 4],
            lo: points[0].xy,
            hi: points[0].xy,
            n,
            tag: Tag {
                role: if hud { HUD } else { 0 },
                ..Tag::default()
            },
        };
        for (dst, p) in result.xy.iter_mut().zip(points) {
            *dst = p.xy;
            for (j, &v) in p.xy.iter().enumerate() {
                result.lo[j] = result.lo[j].min(v);
                result.hi[j] = result.hi[j].max(v);
            }
        }
        if eligible
            && let Some(tag) = slot(va, depth.base).and_then(|i| depth.tags.get(i))
            && tag.depth[..n].iter().all(|&z| z > 0)
        {
            result.tag = *tag;
        }
        result
    }
    fn triangle(&self, k: usize) -> Triangle {
        [0, k, k + 1].map(|i| self.xy[i].map(f64::from))
    }
    fn compare(&self, b: &Self) -> Relation {
        if b.tag.role == HUD {
            return Keep;
        }
        if (0..2).any(|i| self.hi[i] <= b.lo[i] || self.lo[i] >= b.hi[i]) {
            return Separate;
        }
        let mut result = Separate;
        for i in 1..self.n - 1 {
            let u = self.triangle(i);
            let a1 = area(u[0], u[1], u[2]);
            if a1 == 0. {
                continue;
            }
            for j in 1..b.n - 1 {
                let v = b.triangle(j);
                let a2 = area(v[0], v[1], v[2]);
                if a2 == 0. {
                    continue;
                }
                let mut hit = [[0.; 2]; 8];
                let points = intersection(&mut hit, u, v, a2);
                if points.is_empty() {
                    continue;
                }
                match (self.tag.role, b.tag.role) {
                    (SIGN, WALL | LEDGE) if b.tag.height > self.tag.height => {}
                    (DECK, WALL) => {}
                    _ => return Keep,
                }
                // Reciprocal Z is affine over each projected triangle.
                // Require agreement at all extrema, allowing eight depth
                // units and the roundoff of both weighted sums.
                for &p in points {
                    let x = inverse_z(u, p, self.tag.depth, i, a1);
                    let y = inverse_z(v, p, b.tag.depth, j, a2);
                    if x <= 0.
                        || y <= 0.
                        || (x - y).abs() <= 8. * x * y + 32. * f64::EPSILON * (x + y)
                    {
                        return Keep;
                    }
                    let here = if x > y { Nearer } else { Farther };
                    if result != Separate && result != here {
                        return Keep;
                    }
                    result = here;
                }
            }
        }
        result
    }
}

// A sign can overlap both its supporting floor and a higher walkway.
// If its floor blocks a move, draw the walkway later only when every
// intervening object misses it. Work backwards to keep adjacent tile order.
fn cover_sign(draws: &[Surface], order: &mut [u16], initial: usize, floor: usize) -> bool {
    let sign = &draws[order[initial] as usize];
    let (mut pos, mut budget) = (initial, initial);
    for i in (0..floor).rev() {
        let tile = &draws[order[i] as usize];
        if tile.tag.role == HUD {
            break;
        }
        if tile.tag.role != LEDGE
            || tile.tag.height <= sign.tag.height
            || sign.compare(tile) != Farther
        {
            continue;
        }
        let mut clear = true;
        for &other in &order[i + 1..pos] {
            if budget == 0 {
                return pos != initial;
            }
            budget -= 1;
            if tile.compare(&draws[other as usize]) != Separate {
                clear = false;
                break;
            }
        }
        if clear {
            order[i..=pos].rotate_left(1);
            pos -= 1;
        }
    }
    pos != initial
}
pub(super) fn order(draws: &[Surface], order: &mut Vec<u16>) {
    let moving = draws
        .iter()
        .enumerate()
        .filter(|(_, d)| matches!(d.tag.role, DECK | SIGN));
    if moving.clone().count() > MOVING {
        return;
    }
    order.extend(0..draws.len() as u16);
    let mut changed = false;
    for (id, mover) in moving {
        let pos = order.iter().position(|&v| v == id as u16).unwrap();
        let (mut before, mut after, mut floor) = (pos, pos, 0);
        for j in (0..pos).rev() {
            let other = &draws[order[j] as usize];
            match mover.compare(other) {
                Separate => continue,
                Farther => before = j,
                _ => {
                    if mover.tag.role == SIGN
                        && other.tag.role == LEDGE
                        && other.tag.height <= mover.tag.height
                    {
                        floor = j;
                    }
                    break;
                }
            }
        }
        if mover.tag.role == DECK {
            for (j, &idx) in order.iter().enumerate().skip(pos + 1) {
                match mover.compare(&draws[idx as usize]) {
                    Separate => continue,
                    Nearer => after = j,
                    _ => break,
                }
            }
        }
        if before < pos && after > pos {
            continue;
        }
        if before < pos {
            order[before..=pos].rotate_right(1);
            changed = true;
        } else if after > pos {
            order[pos..=after].rotate_left(1);
            changed = true;
        }
        if floor != 0 {
            changed |= cover_sign(draws, order, before, floor);
        }
    }
    if !changed {
        order.clear();
    }
}
