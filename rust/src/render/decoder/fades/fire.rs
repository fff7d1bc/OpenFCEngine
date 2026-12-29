//! Only a nearby edge can soften a flame. The two-part core can sort on
//! the far side of the same ramp and must share the projected contour.
use super::super::{
    FirePass, Pages,
    geometry::{ADD, FLAT, SOLID},
};
use super::{Face, Mesh, Terrain, Vertex, distance, packet, sqrt};
use crate::{
    render::overlay::{Billboard, Corner},
    terrain::CELL,
};
const IX: [usize; 4] = [0, 1, 2, 5];
fn dot(a: [f32; 3], b: [f32; 3]) -> f32 {
    a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}
fn strength(s: &Billboard, a: Corner, b: Corner) -> f32 {
    let xyz = |v: Corner| [v.x, v.y, v.z];
    let origin = xyz(a);
    let offset = |p: [i32; 3]| core::array::from_fn(|i| p[i] as f32 - origin[i] as f32);
    let delta = offset(xyz(b));
    let n = dot(delta, delta);
    if n == 0. {
        return 0.;
    }
    let mut at = offset(s.center);
    let t = (dot(at, delta) / n).clamp(0., 1.);
    for i in 0..3 {
        at[i] -= t * delta[i];
    }
    (2. - sqrt(dot(at, at)) / s.radius as f32).min(1.)
}
type Contour = [[f32; 3]; 3];
fn edge(
    s: &Billboard,
    sprite: &[Vertex],
    face: &Face,
    tile: &[Vertex],
    indices: &[u8],
    tip: Option<[&[Vertex]; 2]>,
) -> Option<(f32, Contour)> {
    if face.count != 4 {
        return None;
    }
    let limit = CELL as f32 + 2. * s.radius as f32;
    if (s.center[0] as f32 - face.points[0].x as f32).abs() > limit
        || (s.center[2] as f32 - face.points[0].z as f32).abs() > limit
    {
        return None;
    }
    let mut overlap = 0xff;
    let mut winding = 0.;
    let mut planes = [[0., 0., -1.]; 3];
    let mut edges = 0;
    let mut amount = 0f32;
    for i in 0..4 {
        let j = (i + 1) % 4;
        let [a, b, c] = [i, j, (i + 2) % 4].map(|idx| tile[IX[idx]].xy);
        let x = b[0] - a[0];
        let y = b[1] - a[1];
        let turn = x * (c[1] - b[1]) - y * (c[0] - b[0]);
        if turn == 0. || (winding != 0. && turn.signum() != winding) {
            return None;
        }
        winding = turn.signum();
        let side = |v: Vertex| winding * (y * (v.xy[0] - a[0]) - x * (v.xy[1] - a[1]));
        if !IX.iter().any(|&k| side(sprite[k]) < 0.) {
            return None;
        }
        if let Some(tip) = tip {
            for k in 0..8 {
                if side(tip[k / 4][IX[k % 4]]) >= 0. {
                    overlap &= !(1 << k);
                }
            }
        }
        if !IX.iter().any(|&k| side(sprite[k]) > 0.) {
            continue;
        }
        let inverse = winding / sqrt(x * x + y * y);
        *planes.get_mut(edges)? = [y * inverse, -x * inverse, (x * a[1] - y * a[0]) * inverse];
        edges += 1;
        amount = amount.max(strength(s, face.points[i], face.points[j]));
    }
    if edges == 0 || amount == 0. || (tip.is_some() && matches!(overlap, 0 | 0xff)) {
        return None;
    }
    for i in [1, 5] {
        let a = sprite[0].xy;
        let x = sprite[i].xy[0] - a[0];
        let y = sprite[i].xy[1] - a[1];
        let d = IX.map(|j| x * (tile[j].xy[0] - a[0]) + y * (tile[j].xy[1] - a[1]));
        if !d.iter().any(|&s| s > 0.) || !d.iter().any(|&s| s < x * x + y * y) {
            return None;
        }
    }
    if super::super::cutout(tile[0].bounds, indices) {
        return None;
    }
    Some((amount, planes))
}

pub(in crate::render::decoder) fn fade(
    pass: &FirePass,
    terrain: Terrain<'_>,
    mesh: &mut Mesh,
    pages: &Pages,
    scale: f32,
) {
    let Some(sprites) = pass.sprites.get(..pass.count as usize) else {
        return;
    };
    for s in sprites.iter().filter(|s| s.packet != 0 && s.radius > 0) {
        let mut part = [None; 3];
        let mut at = [0; 3];
        for i in 0..mesh.draws.len() {
            let d = mesh.draw(i);
            if d.blend != ADD || d.glow_packet == 0 || d.count != 6 {
                continue;
            }
            let k = match d.shade {
                FLAT if d.glow_packet == s.packet => 0,
                SOLID if s.tip != 0 && d.glow_packet == s.tip => 1,
                SOLID if s.tip != 0 && d.glow_packet == s.tip.wrapping_add(packet::BYTES) => 2,
                _ => continue,
            };
            let shadow = mesh.vertices[d.first as usize].shadow;
            if shadow.surface[3] != 0. || shadow.ids[0] != 0 {
                continue;
            }
            part[k] = Some(d);
            at[k] = i;
        }
        let Some(main) = part[0] else { continue };
        let sprite = &mesh.vertices[main.range()];
        let width = distance(sprite[1], sprite[0]).min(distance(sprite[5], sprite[0]));
        let band = (width * 0.14).min(scale * 38.4);
        if band < 1. {
            continue;
        }
        let tip = part[1].zip(part[2]);
        let first = if tip.is_some() {
            at[0].min(at[1].max(at[2]))
        } else {
            at[0]
        };
        let mut best = 0.;
        let mut contour = None;
        for i in first + 1..mesh.draws.len() {
            let d = mesh.draw(i);
            if d.blend != 0 || d.world_texture == 0 || d.count != 6 {
                continue;
            }
            let Some(face) = terrain.face(d.glow_packet) else {
                continue;
            };
            let core = tip
                .filter(|_| i < at[0])
                .map(|(a, b)| [&mesh.vertices[a.range()], &mesh.vertices[b.range()]]);
            if let Some((amount, planes)) = edge(
                s,
                sprite,
                face,
                &mesh.vertices[d.range()],
                pages.indices(d.tex),
                core,
            ) && amount > best
            {
                best = amount;
                contour = Some(planes);
                if best >= 1. {
                    break;
                }
            }
        }
        let Some(planes) = contour else { continue };
        for d in part[..if tip.is_some() { 3 } else { 1 }].iter().flatten() {
            for q in &mut mesh.vertices[d.range()] {
                let [x, y] = q.xy;
                let [a, b, c] = planes.map(|p| (p[0] * x + p[1] * y + p[2]) / band);
                q.shadow.surface = [a, b, c, -2. - best];
            }
        }
    }
}
