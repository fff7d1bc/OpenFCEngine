//! Rings and area weapons own their mesh but borrow the projection buffers.
//! Each octant has one apex, then strips of quads with byte-sized indices.
use super::{Storage, World};
use crate::{geometry::sincos, pool::Route, records::Records};

use crate::terrain::level::POINTS as TERRAIN_POINTS;
pub(crate) const MASK_BUFFER: u32 = 0x511c04;
pub(crate) const HALF_STEPS: u8 = 1;
pub(crate) const FACES: u32 = 4;
pub(crate) const COUNT: u32 = 8;
pub(crate) const VERTICES: u32 = 10;
pub(crate) const COLUMNS: u32 = 12;
pub(crate) const ROWS: u32 = 13;
pub(crate) const POINTS: u32 = 16;
pub(crate) const MASKS: u32 = 20;
pub(crate) const FLAGS: u32 = 24;

const SHAPED: u8 = 16;

#[derive(Debug, PartialEq)]
struct Mesh {
    step: u32,
    rows: u32,
    vertices: u32,
    faces: u32,
}

impl Mesh {
    fn layout(request: i16) -> Option<Self> {
        // Quantize once to a step covering an octant, then count how
        // many of those steps actually fit. Invalid sizes use one step.
        let step = match request {
            1..=512 => 512 / (512 / request as u32),
            _ => 512,
        };
        let n = 512 / step;
        let vertices = 2 * n * (n + 1) + 1;
        (vertices <= 256).then_some(Self {
            step,
            rows: n + 1,
            vertices,
            faces: 2 * n * n,
        })
    }

    fn vertices(&self, r: Records<'_>, mut out: u32, shaped: bool) {
        let mut vertex = |x: i32, y: i32, z: i32| {
            r.set_u16(out, x as u16);
            r.set_u16(out + 2, y as u16);
            r.set_u16(out + 4, z as u16);
            out += 8;
        };
        vertex(0, if shaped { 2048 } else { 4096 }, 0);
        let rise = 2048 / (1024 / self.step) as i32;
        let mut height = 2048;
        for latitude in (self.step..=1024).step_by(self.step as usize) {
            let (sine, cosine) = sincos(r, latitude as u16);
            let radius = sine >> 4;
            let mut y = cosine >> 4;
            if shaped {
                y = (y * height) >> 12;
            }
            for angle in (0..=512).step_by(self.step as usize) {
                let (sine, cosine) = sincos(r, angle);
                vertex(
                    ((sine >> 4) * radius) >> 12,
                    y,
                    ((cosine >> 4) * radius) >> 12,
                );
            }
            height += rise;
        }
    }

    fn faces(&self, r: Records<'_>, mut out: u32) {
        let mut face = |vertices: &[u32]| {
            r.set_u8(out, vertices.len() as u8);
            for (i, &v) in vertices.iter().enumerate() {
                r.set_u8(out + 1 + i as u32, v as u8);
            }
            out += 5;
        };
        for i in 1..self.rows {
            face(&[0, i, i + 1]);
        }
        for strip in (self.rows + 1..self.vertices).step_by(self.rows as usize) {
            for lower in strip..strip + self.rows - 1 {
                let upper = lower - self.rows;
                face(&[upper, lower, lower + 1, upper + 1]);
            }
        }
    }
}

impl<H: Storage> World<'_, H> {
    pub fn create_dome(&self, requested: i16, mode: u8) -> u32 {
        let Some(mesh) = Mesh::layout(requested) else {
            return 0;
        };
        let r = self.r;
        let key = self.host.allocate(28, Route::High);
        if key == 0 {
            return 0;
        }
        r.set_u16(key + VERTICES, mesh.vertices as u16);
        r.set_u16(key + COUNT, mesh.faces as u16);
        let steps = (mesh.rows - 1) as u8;
        r.set_u8(
            key + COLUMNS,
            if mode & HALF_STEPS != 0 {
                steps
            } else {
                steps * 2
            },
        );
        r.set_u8(key + ROWS, steps);
        let vertices = self.host.allocate(8 * mesh.vertices, Route::High);
        r.set_u32(key, vertices);
        if vertices == 0 {
            self.host.free(key);
            return 0;
        }
        let faces = self.host.allocate(5 * mesh.faces, Route::High);
        r.set_u32(key + FACES, faces);
        if faces == 0 {
            self.host.free(vertices);
            self.host.free(key);
            return 0;
        }
        r.set_u8(key + FLAGS, mode);
        r.set_u32(key + POINTS, r.u32(TERRAIN_POINTS));
        r.set_u32(key + MASKS, r.u32(MASK_BUFFER));
        mesh.vertices(r, vertices, mode & SHAPED != 0);
        mesh.faces(r, faces);
        key
    }

    pub fn release_dome(&self, key: u32) {
        if key != 0 {
            self.host.free(self.r.u32(key));
            self.host.free(self.r.u32(key + FACES));
            self.host.free(key);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn quantization_bounds_the_vertex_index_before_allocating() {
        for requested in [i16::MIN, 0, 257, 512, 513, i16::MAX] {
            assert_eq!(
                Mesh::layout(requested).unwrap(),
                Mesh {
                    step: 512,
                    rows: 2,
                    vertices: 5,
                    faces: 2
                }
            );
        }
        assert_eq!(
            Mesh::layout(135).unwrap(),
            Mesh {
                step: 170,
                rows: 4,
                vertices: 25,
                faces: 18
            }
        );
        assert_eq!(Mesh::layout(47).unwrap().vertices, 221);
        assert!(Mesh::layout(46).is_none());
    }
}
