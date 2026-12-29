//! A camera looks at five rows of five sections. Bounds narrow this
//! to quarters and then to the 4 × 4 tile groups in each quarter.
use super::{TILES, entry};
use crate::{
    camera::View,
    contacts::store_vector,
    geometry::{Basis, Vec3, rotate},
    records::Records,
    render::{
        projection::{self, Clip, Frustum},
        wide,
    },
    terrain::{GRID, SECTIONS},
};
use core::array::from_fn;

const BOUNDS: u32 = 0x374;

struct FrustumTest<F> {
    margin: u32,
    overflow: F,
}
impl<F: FnMut(i32)> FrustumTest<F> {
    fn visible(&mut self, r: Records<'_>, center: Vec3, bounds: u32) -> bool {
        let radius = i32::from(r.u16(bounds) as i16) << 4;
        projection::clip(r, center, radius, Frustum::WorldVolume, |side| {
            if self.margin == 0 {
                return side;
            }
            if side < 0 {
                (self.overflow)(side);
                return side;
            }
            wide::horizontal(side as u32, projection::center(r), self.margin)
        }) == Clip::Inside
    }

    /// The stored records are numbered in row order, starting at one.
    /// The camera tests them clockwise.
    fn quarters(&mut self, r: Records<'_>, origin: Vec3, basis: &Basis, bounds: u32) -> u32 {
        let [row, up, col] = *basis;
        let mut mask = 0;
        for q in [1, 2, 4, 3] {
            let record = bounds + 4 * q;
            let corner = offset(origin, basis, q - 1);
            let center = from_fn(|i| corner[i].wrapping_add(row[i].wrapping_add(col[i]) >> 1));
            if self.visible(r, lift(r, center, up, record), record) {
                mask |= 1 << q;
            }
        }
        mask
    }

    fn section(
        &mut self,
        r: Records<'_>,
        section: u32,
        origin: Vec3,
        basis: &Basis,
        half: &Basis,
    ) -> u32 {
        let bounds = section + BOUNDS;
        let center = offset(origin, basis, 3);
        if !self.visible(r, lift(r, center, basis[1], bounds), bounds) {
            return 0;
        }
        let parents = self.quarters(r, origin, basis, bounds);
        let mut visible = 0;
        for q in 1..=4 {
            if parents & (1 << q) != 0 {
                let corner = offset(origin, basis, q - 1);
                visible |= self.quarters(r, corner, half, bounds + 16 * q) << (4 * q);
            }
        }
        tiles(visible)
    }
}

fn offset(origin: Vec3, basis: &Basis, index: u32) -> Vec3 {
    from_fn(|i| {
        origin[i]
            .wrapping_add(if index & 2 != 0 { basis[0][i] } else { 0 })
            .wrapping_add(if index & 1 != 0 { basis[2][i] } else { 0 })
    })
}
fn lift(r: Records<'_>, origin: Vec3, up: Vec3, bounds: u32) -> Vec3 {
    let height = i32::from(r.u16(bounds + 2) as i16) >> 4;
    from_fn(|i| origin[i].wrapping_add(up[i].wrapping_mul(height) >> 8))
}

/// Four child bits per quarter, starting at bit five. The tile stream
/// reads across rows with the upper left group in the highest bit.
pub(crate) fn tiles(visible: u32) -> u32 {
    let mut mask = 0;
    for shift in [5, 7, 13, 15] {
        let cells = visible >> shift;
        mask =
            mask << 4 | (cells & 1) << 3 | (cells & 2) << 1 | (cells & 16) >> 3 | (cells & 32) >> 5;
    }
    mask
}

pub fn prepare(
    r: Records<'_>,
    z: u32,
    x: u32,
    table: u32,
    margin: u32,
    overflow: impl FnMut(i32),
    write: impl FnOnce(Basis),
) {
    let delta = View::relative(r, [(x << 17) as i32, 0, (z << 17) as i32]);
    let mut basis = View::rotation(r);
    let start = rotate(&basis, delta);
    // Round horizontal vectors toward their lower multiple of eight
    // before deriving the smaller bounds. Preserve the full up vector.
    let mut scaled = basis;
    let mut half = basis;
    for i in [0, 2] {
        scaled[i] = basis[i].map(|v| v >> 3);
        basis[i] = basis[i].map(|v| v & !7);
        half[i] = basis[i].map(|v| v >> 1);
    }
    write(scaled);
    let mut view = FrustumTest { margin, overflow };
    for row in 0..TILES {
        for col in 0..TILES {
            let grid = r.u32(GRID);
            let width = r.u32(grid + 4);
            let cell = (x.wrapping_add(row))
                .wrapping_mul(width)
                .wrapping_add(z.wrapping_add(col));
            let section =
                r.u32(r.u32(SECTIONS) + (r.u32((grid + 36).wrapping_add(cell << 2)) & 0xfffc));
            let origin = from_fn(|i| {
                start[i]
                    .wrapping_add(basis[0][i].wrapping_mul(2 * row as i32))
                    .wrapping_add(basis[2][i].wrapping_mul(2 * col as i32))
            });
            let key = entry(table, row, col);
            let mask = view.section(r, section, origin, &basis, &half);
            r.set_u32(key, mask);
            // An invisible cell keeps its old owner and coordinates.
            if mask != 0 {
                r.set_u32(key + 4, section);
                store_vector(r, key + 8, origin);
            }
        }
    }
}
