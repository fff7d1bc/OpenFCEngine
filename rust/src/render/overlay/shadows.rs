//! Conform the original eight-packet fan to the terrain triangles under
//! its footprint. Keep the whole fan if any receiving triangle is full.
use super::{BYTES, CELL, Corner, FACES, Face, PACKETS, Records, Terrain, Vec3};
use crate::{
    contacts::{ORIGIN, Shape},
    render::{
        RENDERER,
        packet::{COMMAND, CURSOR},
    },
};

pub use crate::render::camera::Shadow as Vertex;
pub const LIMIT: usize = 96;
const HASH: usize = 1024;
const TRIANGLES: usize = FACES * 2;
const FAN: usize = 8;
const HITS: usize = 256;

#[derive(Clone, Copy)]
struct Caster {
    first: u32,
    transform: [f32; 8],
    radius: [f32; 2],
}
pub struct Casters {
    count: usize,
    items: [Caster; LIMIT],
}
impl Casters {
    pub(super) const fn new() -> Self {
        Self {
            count: 0,
            items: [Caster {
                first: 0,
                transform: [0.; 8],
                radius: [0.; 2],
            }; LIMIT],
        }
    }
    pub(super) fn clear(&mut self) {
        self.count = 0;
    }
    pub(super) fn is_empty(&self) -> bool {
        self.count == 0
    }
    pub fn len(&self) -> usize {
        self.count
    }
    pub fn cast(
        &mut self,
        r: Records<'_>,
        model: Shape,
        points: &[Vec3; 5],
        support: u32,
        intensity: u32,
    ) {
        // Moving supports have no matching triangle in the terrain stencil.
        if !(1..=97).contains(&intensity) || self.count == LIMIT || support != 0 {
            return;
        }
        let [x, _, z] = points[4].map(|v| v as f32);
        let [ax, az] = [points[0][0] as f32 - x, points[0][2] as f32 - z];
        let [bx, bz] = [points[1][0] as f32 - x, points[1][2] as f32 - z];
        let det = ax * bz - az * bx;
        let radius = [ax.abs() + bx.abs(), az.abs() + bz.abs()];
        if det.abs() < 1024. || radius.into_iter().any(|v| v > (4 * CELL) as f32) {
            return;
        }
        let y = r.u32(model.key() + ORIGIN + 4) as i32 as f32;
        // The shader fades each surface by its own height. The strength
        // here is the original backend's base before any height correction.
        let strength = if r.u32(RENDERER) as i32 > 0 {
            0.75
        } else {
            0.5
        };
        self.items[self.count] = Caster {
            first: r.u32(CURSOR),
            transform: [x, y, z, strength, bz / det, -bx / det, -az / det, ax / det],
            radius,
        };
        self.count += 1;
    }
}

impl Vertex {
    const EMPTY: Self = Self {
        surface: [0.; 4],
        ids: [0; 4],
    };
    fn project(p: Corner) -> Self {
        let w = 1. / p.depth as f32;
        Self {
            surface: [p.x as f32 * w, p.y as f32 * w, p.z as f32 * w, w],
            ..Self::EMPTY
        }
    }
}
const HIDDEN: [Vertex; 6] = {
    let mut vertices = [Vertex::EMPTY; 6];
    vertices[0].ids[0] = 255;
    vertices
};

#[derive(Clone, Copy)]
struct Receiver {
    x: i32,
    z: i32,
    min_y: i32,
    max_y: i32,
    count: usize,
    next: usize,
    edges: u8,
    triangle: usize,
}
impl Receiver {
    const EMPTY: Self = Self {
        x: 0,
        z: 0,
        min_y: 0,
        max_y: 0,
        count: 0,
        next: 0,
        edges: 0,
        triangle: 0,
    };
    fn cell(&self) -> usize {
        ((self.x / CELL) as usize * 73 + (self.z / CELL) as usize) & (HASH - 1)
    }
    fn from([a, b, c]: [Corner; 3], triangle: usize) -> Option<Self> {
        let cross = i64::from(b.x - a.x) * i64::from(c.z - a.z)
            - i64::from(b.z - a.z) * i64::from(c.x - a.x);
        if cross == 0 {
            return None;
        }
        let x = a.x.min(b.x).min(c.x);
        let z = a.z.min(b.z).min(c.z);
        let min_y = a.y.min(b.y).min(c.y);
        let max_y = a.y.max(b.y).max(c.y);
        if max_y - min_y > 2 * CELL
            || a.x.max(b.x).max(c.x) - x != CELL
            || a.z.max(b.z).max(c.z) - z != CELL
        {
            return None;
        }
        // Two square edges identify a tile triangle. The opposite half
        // of a diagonal remains visible until another triangle covers it.
        let edge = |a: Corner, b: Corner| {
            if a.x == b.x {
                if a.x == x { 1 } else { 2 }
            } else if a.z == b.z {
                if a.z == z { 4 } else { 8 }
            } else {
                0
            }
        };
        Some(Self {
            x,
            z,
            min_y,
            max_y,
            triangle,
            edges: edge(a, b) | edge(b, c) | edge(c, a),
            ..Self::EMPTY
        })
    }
}

#[derive(Clone, Copy)]
enum Tag {
    None,
    Surface,
    Hidden,
}

pub struct Shadows {
    pub count: usize,
    pub base: u32,
    pub transforms: [[f32; 8]; LIMIT],
    vertices: [[Vertex; 6]; FACES],
    tags: [Tag; PACKETS],
    pub receivers: usize,
    surfaces: [Receiver; TRIANGLES],
    heads: [usize; HASH],
}
impl Shadows {
    pub const fn new() -> Self {
        Self {
            count: 0,
            base: 0,
            transforms: [[0.; 8]; LIMIT],
            vertices: [[Vertex::EMPTY; 6]; FACES],
            tags: [Tag::None; PACKETS],
            receivers: 0,
            surfaces: [Receiver::EMPTY; TRIANGLES],
            heads: [0; HASH],
        }
    }

    pub fn packets(&self) -> impl Iterator<Item = Option<&[Vertex; 6]>> {
        self.tags.iter().enumerate().map(|(i, tag)| match tag {
            Tag::None => None,
            Tag::Surface => Some(&self.vertices[i]),
            Tag::Hidden => Some(&HIDDEN),
        })
    }

    fn collect(&mut self, index: usize, face: &Face) {
        self.vertices[index] = [Vertex::EMPTY; 6];
        self.tags[index] = Tag::Surface;
        for i in 0..(face.count as usize).saturating_sub(2) {
            let points = [face.points[0], face.points[i + 1], face.points[i + 2]];
            let Some(mut item) = Receiver::from(points, index * 2 + i) else {
                continue;
            };
            let head = &mut self.heads[item.cell()];
            item.next = *head;
            self.surfaces[self.receivers] = item;
            self.receivers += 1;
            *head = self.receivers;
            self.vertices[index][3 * i..3 * i + 3].copy_from_slice(&points.map(Vertex::project));
        }
    }

    fn overlaps(&self, caster: &Caster, item: &Receiver) -> bool {
        let [x, y, z, ..] = caster.transform;
        let [rx, rz] = caster.radius;
        if item.x as f32 >= x + rx
            || (item.x + CELL) as f32 <= x - rx
            || item.z as f32 >= z + rz
            || (item.z + CELL) as f32 <= z - rz
            || item.min_y as f32 > y + 512.
            || item.max_y as f32 <= y - 65536.
        {
            return false;
        }
        // A bridge blocks the part of the street below it only for a
        // caster above that bridge. Resolve each tile independently.
        let mut visible = item.edges;
        let mut n = self.heads[item.cell()];
        while n != 0 {
            let upper = &self.surfaces[n - 1];
            if upper.x == item.x
                && upper.z == item.z
                && upper.min_y > item.max_y
                && upper.max_y as f32 <= y + 512.
            {
                visible &= !upper.edges;
            }
            n = upper.next;
        }
        visible != 0
    }

    fn assign(&mut self, caster: &Caster, packet: usize) {
        let mut hits = [0; HITS];
        let mut count = 0;
        for (i, surface) in self.surfaces[..self.receivers].iter().enumerate() {
            if self.overlaps(caster, surface) {
                if surface.count == 4 || count == HITS {
                    return;
                }
                hits[count] = i;
                count += 1;
            }
        }
        if count == 0 {
            return;
        }
        self.transforms[self.count] = caster.transform;
        self.count += 1;
        for &i in &hits[..count] {
            let surface = &mut self.surfaces[i];
            let tri = surface.triangle;
            let first = 3 * (tri % 2);
            for vertex in &mut self.vertices[tri / 2][first..first + 3] {
                vertex.ids[surface.count] = self.count as u8;
            }
            surface.count += 1;
        }
        self.tags[packet..packet + FAN].fill(Tag::Hidden);
    }

    pub(super) fn conform(
        &mut self,
        r: Records<'_>,
        map: &Terrain,
        casters: &Casters,
        base: u32,
        mut address: impl FnMut(u32) -> u32,
    ) {
        self.base = base;
        self.count = 0;
        self.receivers = 0;
        self.tags.fill(Tag::None);
        self.heads.fill(0);
        for (i, face) in map.faces[..map.count].iter().enumerate() {
            let command = r.u8(map.start + BYTES * i as u32 + COMMAND);
            // The canal surface sits above a separate bed. Give its level
            // triangles the same height ordering as a deck or a road.
            let water = map.flowing[i]
                && face.count >= 3
                && face.points[1..face.count as usize]
                    .iter()
                    .all(|p| p.y == face.points[0].y);
            if command & 8 == 0 || water {
                self.collect(i, face);
            }
        }
        for caster in &casters.items[..casters.count] {
            let Some(offset) = address(caster.first).checked_sub(base) else {
                continue;
            };
            let index = (offset / BYTES) as usize;
            if offset.is_multiple_of(BYTES) && (map.count..=PACKETS - FAN).contains(&index) {
                self.assign(caster, index);
            }
        }
    }
}
