//! Materialize the 111 shapes indexed by a tile. The order fixes the meaning
//! of every mesh ID in stock and custom maps.
use super::World;
use crate::terrain::{CLASSES, CORNERS};

// Three height samples per corner in a 17 x 17 grid.
const NW: u8 = 0;
const NE: u8 = 3;
const SW: u8 = 17 * 3;
const SE: u8 = SW + 3;
const NORTH: u8 = 0b0011;
const SOUTH: u8 = 0b1100;
const EAST: u8 = 0b1010;
const WEST: u8 = 0b0101;
const FLAT: u8 = 0;

#[derive(Clone, Copy, PartialEq, Eq)]
#[repr(u8)]
enum Plane {
    Top,
    Z,
    X,
    Sum,
    Difference,
}

struct Meshes<'a, 'b> {
    world: &'a mut World<'b>,
    next: u32,
}

impl Meshes<'_, '_> {
    fn face(&mut self, plane: Plane, kind: u8, vertices: [u8; 4]) {
        self.world.bytes(CORNERS + 4 * self.next, &vertices);
        self.world
            .bytes(CLASSES + self.next, &[(kind << 3) | plane as u8]);
        self.next += 1;
    }

    fn triangle(&mut self, plane: Plane, kind: u8, [a, b, c]: [u8; 3]) {
        // Repeating the first corner marks a triangle even when viewed edge-on.
        self.face(plane, kind, [a, b, c, a]);
    }

    fn tile(&mut self, raised: u8, first: u8) {
        // Raised corners consume the next height sample.
        for layer in 0..if raised == FLAT { 3 } else { 2 } {
            let [nw, ne, sw, se] =
                core::array::from_fn(|i| [NW, NE, SW, SE][i] + layer + ((raised >> i) & 1));
            if first == 4 {
                self.face(Plane::Top, first, [nw, ne, se, sw]);
            } else {
                let halves = [[nw, ne, sw], [ne, se, sw], [nw, se, sw], [nw, ne, se]];
                for shape in [first, first ^ 1] {
                    self.triangle(Plane::Top, shape, halves[shape as usize]);
                }
            }
        }
    }

    fn wall(&mut self, plane: Plane, kind: u8, [a, b]: [u8; 2]) {
        // The two diagonals are numbered in reverse on Z and X-Z. X+Z
        // reverses winding. Each triangle type retains its own class.
        for diagonal in [false, true] {
            let leading = diagonal == matches!(plane, Plane::Z | Plane::Difference);
            for layer in 0..2 {
                let (lo, hi) = (a + layer, b + layer);
                let (up, far) = (lo + 1, hi + 1);
                let halves = match (plane == Plane::Sum, leading) {
                    (true, true) => [(1, [lo, hi, far]), (0, [lo, far, up])],
                    (true, false) => [(0, [lo, hi, up]), (1, [up, hi, far])],
                    (false, true) => [(0, [lo, up, hi]), (1, [up, far, hi])],
                    (false, false) => [(1, [lo, far, hi]), (0, [lo, up, far])],
                };
                for (offset, vertices) in halves {
                    self.triangle(plane, kind + offset, vertices);
                }
            }
        }
    }

    fn boundary(&mut self, plane: Plane, kind: u8, [a, b]: [u8; 2], layer: u8) {
        self.face(plane, kind, [a, a + 1, b + 1, b].map(|v| v + layer))
    }
}

impl World<'_> {
    pub fn terrain(&mut self) {
        use Plane::*;
        let mut mesh = Meshes {
            world: self,
            next: 0,
        };
        // 60 triangles, including four diagonal saddles, then 11 whole tiles.
        for (raised, first) in [
            (FLAT, 1),
            (FLAT, 2),
            (NORTH, 2),
            (NORTH, 1),
            (SOUTH, 3),
            (SOUTH, 0),
            (EAST, 2),
            (EAST, 0),
            (WEST, 1),
            (WEST, 3),
            (0b0110, 1),
            (0b1001, 2),
            (0b1001, 0),
            (0b0110, 2),
        ] {
            mesh.tile(raised, first);
        }
        for raised in [NORTH, SOUTH, EAST, WEST, FLAT] {
            mesh.tile(raised, 4);
        }

        // 32 wall triangles, then 8 whole walls. The final two directions
        // interleave by layer, unlike the diagonal directions.
        mesh.wall(X, 9, [NW, SW]);
        mesh.wall(Z, 11, [NW, NE]);
        mesh.wall(Sum, 5, [SW, NE]);
        mesh.wall(Difference, 7, [NW, SE]);
        for layer in 0..2 {
            mesh.boundary(Sum, 13, [SW, NE], layer);
        }
        for layer in 0..2 {
            mesh.boundary(Difference, 14, [NW, SE], layer);
        }
        for layer in 0..2 {
            mesh.boundary(X, 15, [NW, SW], layer);
            mesh.boundary(Z, 16, [NW, NE], layer);
        }
        debug_assert_eq!(mesh.next, 111);
    }
}
