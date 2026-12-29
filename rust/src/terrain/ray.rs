//! Walk the grid in the direction of the longer axis. All segment
//! endpoints are world XYZ. Only the stepper uses 5 extra precision bits.
#![forbid(unsafe_code)]
use super::{CELL, Column, Face, LAST_SURFACE, MAX_FACES, Records, Vec3, dimensions};
use crate::geometry::{distance2, product};

#[derive(Default, Clone, Copy, Debug, Eq, PartialEq)]
pub struct Hit {
    pub point: Vec3,
    pub top: i32,
    pub surface: u32,
}

fn crosses_floor(r: Records<'_>, column: &Column, face: Face, start: Vec3, end: Vec3) -> bool {
    let [a, b, c] = column.heights(r, face);
    let p = start[1] >> 8;
    let q = end[1] >> 8;
    if p.max(q) < a.min(b).min(c) || p.min(q) > a.max(b).max(c) {
        return false;
    }
    let (u, v, t, z, anchor) = match face.class(r) >> 3 {
        0 => (32, 0, 0, 0, a),
        1 => (0, 32, -32, 32, b),
        2 => (32, 32, 0, 0, a),
        3 | 4 => (32, 0, 32, 0, a),
        _ => return false,
    };
    let normal = [
        t * (b - a) - u * (c - a),
        u * 32 - t * v,
        v * (c - a) - 32 * (b - a),
    ];
    let side = |[x, y, px]: Vec3| {
        y.wrapping_sub(anchor << 8)
            .wrapping_mul(normal[1])
            .wrapping_add(px.wrapping_sub(z).wrapping_mul(normal[2]))
            .wrapping_add(x.wrapping_mul(normal[0]))
    };
    // Equal signed values count as a hit, even on the same side.
    (side(start) ^ side(end)) <= 0
}

#[derive(Clone, Copy, PartialEq)]
enum Wall {
    X,
    Z,
    Sum,
    Difference,
}

enum Crossing {
    Miss,
    Parallel,
    At(Vec3),
}

fn divide(n: i32, d: i32) -> i32 {
    if d == 0 { 0 } else { n.wrapping_div(d) }
}

impl Wall {
    fn of(class: u8) -> Option<Self> {
        match class & 7 {
            1 => Some(Self::X),
            2 => Some(Self::Z),
            3 => Some(Self::Sum),
            4 => Some(Self::Difference),
            _ => None,
        }
    }

    fn crossing(self, start: Vec3, end: Vec3, selection: &mut Footprint) -> Crossing {
        if matches!(self, Self::X | Self::Z) {
            let axis = if self == Self::X { 0 } else { 2 };
            if start[axis] > 0 && end[axis] > 0 {
                return Crossing::Miss;
            }
            return Crossing::At(if start[axis] == 0 { start } else { end });
        }
        let side = |[x, _, z]: Vec3| {
            if self == Self::Sum {
                z.wrapping_add(x).wrapping_sub(CELL)
            } else {
                z.wrapping_sub(x)
            }
        };
        let last = side(end);
        // Diagonals set the next threshold even when the height or the
        // direction later excludes this wall.
        selection.limit = last;
        if last != 0 && (side(start) ^ last) >= 0 {
            return Crossing::Miss;
        }
        let dz = end[2].wrapping_sub(start[2]);
        if dz == 0 {
            return Crossing::At(start);
        }
        let dx = end[0].wrapping_sub(start[0]);
        let (divisor, origin) = if self == Self::Sum {
            (dx.wrapping_add(dz), CELL)
        } else {
            (dx.wrapping_sub(dz), 0)
        };
        if divisor == 0 {
            return Crossing::Parallel;
        }
        let z = divide(
            dx.wrapping_mul(start[2])
                .wrapping_add(origin.wrapping_sub(start[0]).wrapping_mul(dz)),
            divisor,
        );
        let x = if self == Self::Sum {
            CELL.wrapping_sub(z)
        } else {
            z
        };
        let dy = divide(
            z.wrapping_sub(start[2])
                .wrapping_mul(end[1].wrapping_sub(start[1])),
            dz,
        );
        Crossing::At([x, start[1].wrapping_add(dy), z])
    }

    fn span(self, band: u8, corners: [i32; 4], point: Vec3) -> (i32, i32) {
        let upper = match self {
            Self::X => 12,
            Self::Z => 10,
            Self::Sum => 6,
            Self::Difference => 8,
        };
        let [a, b, c, _] = corners;
        // A three-corner wall repeats a vertex at its narrow end.
        let [a, b, c, d] = if band == upper {
            [a, a, b, c]
        } else if band + 1 == upper && self == Self::Sum {
            [a, c, b, b]
        } else if band + 1 == upper {
            [a, b, c, c]
        } else {
            corners
        };
        let along = if self == Self::Z { point[0] } else { point[2] };
        let height =
            |from: i32, to: i32| (from << 8).wrapping_add((to - from).wrapping_mul(along) >> 5);
        let first = height(a, d);
        let second = height(b, c);
        (first.min(second), first.max(second))
    }
}

/// All eight rays around a player share a limit. A regular ray starts
/// with the last wall preferred. A beam starts with the nearest wall.
#[derive(Default)]
#[repr(transparent)]
pub struct Footprint {
    limit: i32,
}

impl Footprint {
    fn select(&mut self, candidates: &[Hit], start: Vec3) -> Option<Hit> {
        let mut chosen = *candidates.last()?;
        if candidates.len() > 1 {
            for &wall in candidates.iter().rev() {
                let distance = distance2(
                    wall.point[2].wrapping_sub(start[2]),
                    wall.point[0].wrapping_sub(start[0]),
                );
                if distance < self.limit {
                    self.limit = distance;
                    chosen = wall;
                }
            }
        }
        Some(chosen)
    }

    fn cell(&mut self, r: Records<'_>, first: Vec3, last: Vec3, floors: bool) -> Option<Hit> {
        let x = first[0].wrapping_add(last[0]) / 2;
        let z = first[2].wrapping_add(last[2]) / 2;
        let column = Column::at(r, x, z)?;
        let base_x = x & !(CELL - 1);
        let base_z = z & !(CELL - 1);
        let local = |[x, y, z]: Vec3| [x.wrapping_sub(base_x), y, z.wrapping_sub(base_z)];
        let start = local(first);
        let end = local(last);
        let mut walls = [Hit::default(); MAX_FACES];
        let mut count = 0;
        for face in column.faces(r) {
            if face.mesh <= LAST_SURFACE {
                if floors && crosses_floor(r, &column, face, start, end) {
                    let point = if last[1] >> 8 < first[1] >> 8 {
                        first
                    } else {
                        last
                    };
                    return Some(Hit {
                        point,
                        top: point[1],
                        surface: (column.material(r, face) << 8) | 5,
                    });
                }
                continue;
            }
            let class = face.class(r);
            let Some(wall) = Wall::of(class) else {
                continue;
            };
            let point = match wall.crossing(start, end, self) {
                Crossing::Miss => continue,
                Crossing::Parallel => return None,
                Crossing::At(point) => point,
            };
            let (low, high) = wall.span(class >> 3, column.heights(r, face), point);
            if point[1] > low && point[1] < high {
                walls[count] = Hit {
                    point,
                    top: high,
                    surface: (column.material(r, face) << 8) | u32::from(class & 7),
                };
                count += 1;
            }
        }
        let mut chosen = self.select(&walls[..count], start)?;
        chosen.point[0] = chosen.point[0].wrapping_add(base_x);
        chosen.point[2] = chosen.point[2].wrapping_add(base_z);
        Some(chosen)
    }
}

const STEP: i32 = CELL << 5;
const NONE: i32 = 1 << 30;

struct Axes {
    x_major: bool,
    reverse: bool,
    start: [i32; 2],
    end: [i32; 2],
    span: [i32; 2],
}

impl Axes {
    fn new([x, _, z]: Vec3, [ex, _, ez]: Vec3) -> Self {
        let x_major = ex.wrapping_sub(x).wrapping_abs() > ez.wrapping_sub(z).wrapping_abs();
        let mut start = if x_major { [x, z] } else { [z, x] };
        let mut end = if x_major { [ex, ez] } else { [ez, ex] };
        let reverse = end[0].wrapping_sub(start[0]) < 0;
        if reverse {
            start = start.map(i32::wrapping_neg);
            end = end.map(i32::wrapping_neg);
        }
        let span = [end[0].wrapping_sub(start[0]), end[1].wrapping_sub(start[1])];
        Self {
            x_major,
            reverse,
            start,
            end,
            span,
        }
    }
    fn world(&self, point: [i32; 2], y: i32) -> Vec3 {
        let [a, b] = point.map(|v| {
            let n = v.wrapping_add(16) >> 5;
            if self.reverse { n.wrapping_neg() } else { n }
        });
        let height = y.wrapping_add(16) >> 5;
        if self.x_major {
            [a, height, b]
        } else {
            [b, height, a]
        }
    }
}

fn slope(delta: i32, span: i32) -> i32 {
    if span < 128 {
        return delta << 10;
    }
    let factor = 0x80000000u32 / ((span as u32) >> 6);
    let result = product(factor as i32, delta.wrapping_abs());
    if delta < 0 {
        result.wrapping_neg()
    } else {
        result
    }
}

fn offset(slope: i32, distance: i32) -> i32 {
    product(slope, distance) >> 5
}

/// The first boundary is rounded once. Subsequent steps advance from
/// that accumulator so a long grazing ray cannot drift into another tile.
#[derive(Default)]
struct Boundary {
    major: i32,
    minor: i32,
    y: i32,
    major_step: i32,
    minor_step: i32,
    rise: i32,
}

impl Boundary {
    fn absent() -> Self {
        Self {
            major: NONE,
            ..Self::default()
        }
    }
    fn major(axes: &Axes, y: i32, dy: i32) -> Self {
        if axes.start[0] >> 18 == axes.end[0] >> 18 {
            return Self::absent();
        }
        let major = (axes.start[0] & !(STEP - 1)).wrapping_add(STEP);
        let distance = major.wrapping_sub(axes.start[0]);
        let sideways = slope(axes.span[1], axes.span[0]);
        let rise = slope(dy, axes.span[0]);
        Self {
            major,
            minor: axes.start[1].wrapping_add(offset(sideways, distance)),
            y: y.wrapping_add(offset(rise, distance)),
            major_step: STEP,
            minor_step: sideways >> 3,
            rise: rise >> 3,
        }
    }
    fn minor(axes: &Axes, y: i32, dy: i32) -> Self {
        let crossings = (axes.end[1] >> 18) - (axes.start[1] >> 18);
        if crossings == 0 {
            return Self::absent();
        }
        let reverse = crossings < 0;
        let minor = (axes.start[1] & !(STEP - 1)).wrapping_add(if reverse { 0 } else { STEP });
        let distance = minor.wrapping_sub(axes.start[1]);
        let minor_step = if reverse { -STEP } else { STEP };
        // One crossing uses a point fraction rather than a repeating
        // slope. Their truncations differ on long shallow segments.
        if crossings.abs() == 1 {
            let divisor = axes.span[1].unsigned_abs() >> 1;
            let fraction = product(
                0x80000000u32.checked_div(divisor).unwrap_or(0) as i32,
                distance.wrapping_abs(),
            );
            return Self {
                major: axes.start[0].wrapping_add(product(fraction, axes.span[0])),
                minor,
                y: y.wrapping_add(product(fraction, dy)),
                major_step: NONE >> 3,
                minor_step,
                rise: dy >> 3,
            };
        }
        let span = if reverse {
            axes.span[1].wrapping_neg()
        } else {
            axes.span[1]
        };
        let sideways = slope(axes.span[0], span);
        let rise = slope(dy, span);
        let forward = |step| {
            let n = offset(step, distance);
            if reverse { n.wrapping_neg() } else { n }
        };
        Self {
            major: axes.start[0].wrapping_add(forward(sideways)),
            minor,
            y: y.wrapping_add(forward(rise)),
            major_step: sideways >> 3,
            minor_step,
            rise: rise >> 3,
        }
    }
    fn next(&mut self, axes: &Axes) -> Vec3 {
        let current = axes.world([self.major, self.minor], self.y);
        self.major = self.major.wrapping_add(self.major_step);
        self.minor = self.minor.wrapping_add(self.minor_step);
        self.y = self.y.wrapping_add(self.rise);
        current
    }
}

impl Footprint {
    pub fn trace(&mut self, r: Records<'_>, from: Vec3, to: Vec3, floors: bool) -> Option<Hit> {
        let start = from.map(|v| v << 5);
        let end = to.map(|v| v << 5);
        let (_, width, height) = dimensions(r);
        for (axis, limit) in [(0, height << 22), (2, width << 22)] {
            if !(0..limit).contains(&start[axis]) || !(0..limit).contains(&end[axis]) {
                return None;
            }
        }
        let axes = Axes::new(start, end);
        let dy = end[1].wrapping_sub(start[1]);
        let mut major = Boundary::major(&axes, start[1], dy);
        let mut minor = Boundary::minor(&axes, start[1], dy);
        let mut first = axes.world(axes.start, start[1]);
        loop {
            let next = if major.major <= minor.major {
                &mut major
            } else {
                &mut minor
            };
            if next.major >= axes.end[0] {
                return self.cell(r, first, axes.world(axes.end, end[1]), floors);
            }
            let last = next.next(&axes);
            if let Some(hit) = self.cell(r, first, last, floors) {
                return Some(hit);
            }
            first = last;
        }
    }
}

pub fn cast(r: Records<'_>, from: Vec3, to: Vec3, floors: bool) -> Option<Hit> {
    Footprint::default().trace(r, from, to, floors)
}

pub fn beam(r: Records<'_>, from: Vec3, to: Vec3) -> Option<Hit> {
    Footprint { limit: i32::MAX }.trace(r, from, to, true)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn rejected_diagonal_changes_only_this_walk() {
        let mut walk = Footprint::default();
        let walls = [0, 544, 4096].map(|x| Hit {
            point: [x, 0, 0],
            ..Hit::default()
        });
        let start = [0; 3];
        assert_eq!(walk.select(&walls, start), Some(walls[2]));
        let missed = Wall::Difference.crossing([0, 0, 1], [0, 0, 7409], &mut walk);
        assert!(matches!(missed, Crossing::Miss));
        assert_eq!(walk.select(&walls[1..], start), Some(walls[1]));
        // The distances are now equal to or above the saved threshold.
        assert_eq!(walk.select(&walls[1..], start), Some(walls[2]));
        assert_eq!(walk.select(&walls, start), Some(walls[0]));
        assert_eq!(walk.select(&walls, start), Some(walls[2]));
        let _ = Wall::Difference.crossing([1, 0, 0], [2, 0, 0], &mut walk);
        assert_eq!(walk.limit, -2);
        let _ = Wall::Difference.crossing([0, 0, 1], [0, 0, 8192], &mut walk);
        assert_eq!(Footprint::default().select(&walls, start), Some(walls[2]));
        assert_eq!(walk.select(&walls, start), Some(walls[0]));
    }
}
