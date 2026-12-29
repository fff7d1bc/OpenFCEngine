//! Actor and effect shadows use the same five world samples. The depth
//! observer sees their original heights. Only projection flattens them.
#![forbid(unsafe_code)]
use super::{
    effects::Projection,
    packet::{BLEND, COMMAND, FORMAT, Packet},
};
use crate::{
    camera::View,
    contacts::{DRAW_FLAGS, ORIGIN, Shape},
    geometry::{Vec3, model_vector},
    records::Records,
    render::RENDERER,
};

pub trait Shadows: Projection {
    fn floor(&self, r: Records<'_>, model: Shape, support: bool) -> (i32, u32);
    fn cast(
        &self,
        r: Records<'_>,
        model: Shape,
        points: &[Vec3; 5],
        ground: i32,
        support: u32,
        strength: u32,
    );
}

fn extent(r: Records<'_>, key: u32) -> i32 {
    let v = i32::from(r.u16(key) as i16);
    v + v / 4
}

fn world(r: Records<'_>, model: Shape) -> [Vec3; 5] {
    let bounds = model.frame_box(r, model.box_table(r));
    let x = i32::from(r.u16(bounds) as i16);
    let z = i32::from(r.u16(bounds + 4) as i16);
    let dx = extent(r, bounds + 6);
    let dz = extent(r, bounds + 10);
    let pose = model.pose(r);
    [
        [x - dx, 0, z],
        [x, 0, z - dz],
        [x + dx, 0, z],
        [x, 0, z + dz],
        [x, 0, z],
    ]
    .map(|point| pose.model_point(point))
}

type Point = [i16; 3];

fn midpoint(center: Point, a: Point, b: Point) -> Point {
    core::array::from_fn(|i| {
        let sum = i32::from(a[i]) + i32::from(b[i]);
        if i == 2 {
            return (sum >> 1) as i16;
        }
        let c = i32::from(center[i]);
        (c + ((3 * (sum - 2 * c)) >> 2)) as i16
    })
}
fn depth(center: i16, a: i16, b: i16) -> u32 {
    let c = i32::from(center);
    (((5 * (c + i32::from(a) + i32::from(b)) + c) >> 4) - 512) as u32
}

fn fan(r: Records<'_>, points: [Point; 5], strength: u32) {
    let center = points[4];
    let shade = (strength * 0x01010100) | 255;
    for i in 0..4 {
        let a = points[i];
        let b = points[(i + 1) & 3];
        let middle = midpoint(center, a, b);
        for (from, to) in [(a, middle), (middle, b)] {
            let packet = Packet::allocate(r);
            r.set_u8(packet.0 + COMMAND, 0x5b);
            r.set_u8(packet.0 + BLEND, 3);
            r.set_u32(packet.colour(0), shade);
            r.set_u32(packet.colour(1), 255);
            r.set_u32(packet.colour(2), 255);
            r.set_u8(packet.0 + FORMAT, 7);
            for (index, [x, y, _]) in [center, from, to].into_iter().enumerate() {
                packet.set_xy(r, index as u32, [i32::from(x), i32::from(y)]);
            }
            r.set_u32(packet.0, depth(center[2], from[2], to[2]));
        }
    }
}

pub fn draw(r: Records<'_>, screen: &impl Shadows, model: Shape) {
    let support = r.u8(model.key() + DRAW_FLAGS) & 32 != 0;
    let (ground, owner) = screen.floor(r, model, support);
    let delta = (r.u32(model.key() + ORIGIN + 4) as i32).wrapping_sub(ground);
    let height = (delta >> 4) as i16;
    if height < -16 {
        return;
    }
    let strength = if r.u32(RENDERER) as i32 > 0 { 96 } else { 64 };
    let strength = strength - (((i32::from(height) >> 1) * strength) >> 11);
    if strength < 0 {
        return;
    }
    let world = world(r, model);
    let matrix = View::rotation(r);
    let mut points = world.map(|[x, _, z]| {
        let at = [x, ground, z];
        let relative = core::array::from_fn(|i| {
            at[i].wrapping_sub(View::eye_component(r, i as u32) as i32) >> 4
        });
        model_vector(&matrix, relative).map(|p| p as i16)
    });
    let mut masks = [0; 5];
    screen.points(r, &mut points, &mut masks);
    // The projected center may be clipped even when the footprint spans
    // both sides of the viewport. Only the four outer vertices vote.
    if masks[0] | masks[1] | masks[2] | masks[3] != 192 {
        return;
    }
    screen.cast(r, model, &world, ground, owner, strength as u32);
    fan(r, points, strength as u32);
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{
        camera::VIEW,
        contacts::{store_basis, store_vector},
        records::fixture,
        render::packet::{BYTES, CURSOR},
    };
    use core::cell::Cell;

    struct Display {
        expected: u32,
        accept: bool,
        casts: Cell<u32>,
    }
    impl Projection for Display {
        fn mesh(&self, _: Records<'_>, _: u32, _: u32, _: u32) {
            unreachable!()
        }
        fn points(&self, r: Records<'_>, points: &mut [[i16; 3]], masks: &mut [u8]) {
            assert_eq!(r.u32(CURSOR), 0x504000);
            assert_eq!(points[4], [0, 2, 4096]);
            assert_eq!(points[0], [-160, 2, 4096]);
            assert_eq!(points[1], [0, 2, 3776]);
            masks.copy_from_slice(&[64, 128, 64, if self.accept { 0 } else { 1 }, 1]);
        }
    }
    impl Shadows for Display {
        fn floor(&self, _: Records<'_>, _: Shape, support: bool) -> (i32, u32) {
            assert!(support);
            (32, 12)
        }
        fn cast(
            &self,
            _: Records<'_>,
            _: Shape,
            points: &[Vec3; 5],
            ground: i32,
            support: u32,
            strength: u32,
        ) {
            assert_eq!(points[4], [0, 48, 65536]);
            assert_eq!((ground, support, strength), (32, 12, self.expected));
            self.casts.set(self.casts.get() + 1);
        }
    }

    #[test]
    fn one_support_sample_precedes_eight_triangles_and_the_center_does_not_vote() {
        fixture(0x480000, 0xa0000, |r| {
            let model = Shape::at(0x500000);
            let at = model.key();
            let matrix = [[65536, 0, 0], [0, 65536, 0], [0, 0, 65536]];
            r.set_u32(at, 0x501000);
            r.set_u32(0x501000 + 52, 0x502000);
            r.set_u8(at + DRAW_FLAGS, 32);
            r.set_u16(0x502000 + 14, 128);
            r.set_u16(0x502000 + 18, 256);
            store_basis(r, at + 4, matrix);
            store_vector(r, at + 40, [0, 48, 65536]);
            r.set_u32(VIEW, 0x503000);
            store_basis(r, 0x503000 + 40, matrix);
            for (accept, hardware) in [(false, false), (true, false), (true, true)] {
                r.set_u32(RENDERER, hardware.into());
                r.set_u32(CURSOR, 0x504000);
                let screen = Display {
                    expected: if hardware { 96 } else { 64 },
                    accept,
                    casts: Cell::default(),
                };
                draw(r, &screen, model);
                assert_eq!(screen.casts.get(), u32::from(accept));
                assert_eq!(r.u32(CURSOR), 0x504000 + u32::from(accept) * 8 * BYTES);
            }
        });
    }

    #[test]
    fn expansion_wraps_after_rounding_the_two_signed_axes() {
        assert_eq!(
            midpoint([0, 0, 0], [-1, 32767, 1], [0, 32767, -2]),
            [-1, -16386, -1]
        );
        assert_eq!(depth(4096, 4096, 4096), 3584);
        assert_eq!(depth(-1, 0, 0) as i32, -513);
    }
}
