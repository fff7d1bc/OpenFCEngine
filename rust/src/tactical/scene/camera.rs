//! Project the pilot height onto the ground for the 5x5 terrain table.
use super::POSITION;
use crate::{
    actors::grid,
    camera::VIEW,
    contacts::{basis, store_vector, vector},
    geometry::{Basis, product, rotate},
    records::Records,
    render::model::BASE_LIGHT,
};
const LAMP: u32 = 0x48b7a8;
pub fn lamp(r: Records<'_>) {
    let matrix = basis(r, r.u32(VIEW) + 40);
    store_vector(r, BASE_LIGHT, rotate(&matrix, vector(r, LAMP)));
}

fn ray(camera: i32, actor: i32, pitch: i32) -> i32 {
    let below = actor.wrapping_neg();
    let dy = camera.wrapping_sub(actor).wrapping_sub(below.min(0));
    // The PC keeps the numerator for slopes of zero and one.
    let divisor = (pitch.wrapping_abs() >> 1) as u32;
    let reciprocal = 0x80000000u32.checked_div(divisor).unwrap_or(0x80000000);
    let distance = product(dy.wrapping_abs(), reciprocal as i32);
    if (pitch > 0) != (dy > 0) {
        distance.wrapping_neg()
    } else {
        distance
    }
}

/// The visibility table has 25 tiles of 20 bytes each. Keep signed
/// origins for preparation. The draw pass reloads their low bytes.
pub fn table(slot: u32) -> u32 {
    grid::FIELDS + 500 * slot
}
pub fn prepare(
    r: Records<'_>,
    slot: u32,
    actor: u32,
    terrain: impl FnOnce(u32, u32, u32) -> Basis,
) -> Basis {
    let view = r.u32(VIEW);
    let [x, y, z] = vector(r, view + 124);
    let [dx, pitch, dz] = vector(r, view + 112);
    let distance = ray(y, r.u32(actor + POSITION + 4) as i32, pitch);
    let z = z.wrapping_sub(product(dz, distance));
    let x = x.wrapping_sub(product(dx, distance));
    r.set_u32(grid::CENTERS + 8 * slot, z as u32);
    r.set_u32(grid::CENTERS + 8 * slot + 4, x as u32);
    let z = ((z >> 17) - 2) as u32;
    let x = ((x >> 17) - 2) as u32;
    let scaled = terrain(z, x, table(slot));
    r.set_u8(grid::ORIGINS + 2 * slot, z as u8);
    r.set_u8(grid::ORIGINS + 2 * slot + 1, x as u8);
    scaled
}
pub fn origin(r: Records<'_>, slot: u32) -> [u32; 2] {
    [0, 1].map(|i| r.u8(grid::ORIGINS + 2 * slot + i).into())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{contacts::store_basis, records::fixture};
    #[test]
    fn small_slopes_and_the_sign_of_the_actor_determine_the_center() {
        assert_eq!(ray(4096, 1000, 65536), 4096);
        assert_eq!(ray(-4096, -2000, 65536), -2096);
        assert_eq!(ray(4096, -1000, -65536), -5096);
        assert_eq!(ray(8, 3, 65536), 8);
        assert_eq!(ray(8, -3, 65536), 11);
        assert_eq!(ray(8, -3, -65536), -11);
        assert_eq!(ray(1, 0, 1), -32768);
        assert_eq!(ray(1, 0, 0), 32768);
        assert_eq!(ray(1, 0, -1), 32768);
        assert_eq!(ray(0, 0, i32::MIN), 0);
    }
    #[test]
    fn preparation_keeps_negative_tile_coordinates_until_drawing() {
        fixture(0x480000, 0xa0000, |r| {
            let view = 0x500000;
            let actor = 0x500200;
            r.set_u32(VIEW, view);
            let scaled = [[0, 0, 65536], [0, -65536, 0], [65536, 0, 0]];
            store_basis(r, view + 40, scaled);
            store_vector(r, LAMP, [1, 7, -4]);
            lamp(r);
            assert_eq!(vector(r, BASE_LIGHT), [-4, -7, 1]);
            store_vector(r, view + 124, [0x40000, 65536, -1]);
            store_vector(r, view + 112, [65536, 65536, 0]);
            let result = prepare(r, 1, actor, |z, x, table| {
                assert_eq!((z as i32, x as i32), (-3, -1));
                assert_eq!(table, grid::FIELDS + 500);
                assert_eq!(r.u32(grid::CENTERS + 8), u32::MAX);
                assert_eq!(r.u32(grid::CENTERS + 12), 0x30000);
                assert_eq!(origin(r, 1), [0, 0]);
                scaled
            });
            assert_eq!(result, scaled);
            assert_eq!(origin(r, 1), [253, 255]);
        });
    }
}
