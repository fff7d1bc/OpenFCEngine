use super::*;
use crate::{
    camera::VIEW,
    contacts::{IDENTITY, store_basis},
    geometry::Basis,
    records::fixture,
};

const UNIT: Basis = [[65536, 0, 0], [0, 65536, 0], [0, 0, 65536]];
const CAMERA: u32 = 0x4ab000;

#[test]
fn the_camera_selector_can_alias_the_translation() {
    fixture(0x480000, 0xa0000, |r| {
        let saved = [CAMERA as i32, -16, i32::MAX];
        store_vector(r, VIEW, saved);
        let next = CAMERA - 0x800;
        r.set_u32(CAMERA + 124, 0x800);
        r.set_u32(next + 128, 17);
        r.set_u32(next + 132, i32::MIN as u32);
        store_basis(r, next + 40, UNIT);
        view(r, VIEW - ORIGIN, |i, column| {
            if i == 3 {
                assert_eq!(column, [next as i32, -33, -1]);
                store_vector(r, VIEW, [0; 3]);
            }
        });
        assert_eq!(vector(r, VIEW), saved);
    });
}

#[test]
fn light_products_wrap_together_before_the_final_shift() {
    let vectors = [
        [0, 0, 0],
        [1, -5, 15],
        [-1, 4, 1025],
        [8192, 0, 0],
        [i32::MIN + 1, i32::MAX, i32::MIN],
        [-65536, 0x7ffe0001, 0x73339999],
    ];
    for axis in vectors {
        for light in vectors {
            let sum = axis
                .into_iter()
                .zip(light)
                .map(|(a, b)| i64::from(a).div_euclid(4) * i64::from(b).div_euclid(4))
                .sum::<i64>();
            assert_eq!(light_row(axis, light), (sum as i32).div_euclid(4096));
        }
    }
}

const INSTANCE: u32 = 0x4ab100;
const MODEL: u32 = 0x4ab200;
const BLOCK: u32 = 0x4ab300;
const POINTS: u32 = 0x4ab400;
const CLIPS: u32 = 0x4ab500;
const PART: u32 = 0x4ab600;
const MOTION: u32 = 0x4ab700;

struct OnePoint(i32);
impl Display for OnePoint {
    fn horizontal(&self, _: Records<'_>, x: i32) -> i32 {
        x
    }
    fn project(&self, r: Records<'_>, points: u32, clips: u32, count: u32) {
        assert_eq!((points, clips, count), (POINTS, CLIPS, 1));
        assert_eq!(packed(r, points), [self.0, -2, 4099]);
        assert_eq!(r.u16(points + 6), 601);
    }
}

#[test]
fn the_same_vertex_follows_a_rigid_model_a_joint_or_a_detached_piece() {
    fixture(0x480000, 0xa0000, |r| {
        let shape = Shape::at(INSTANCE);
        assert!(!prepare(r, &OnePoint(0), shape, || panic!()));
        r.set_u32(INSTANCE, MODEL);
        assert!(!prepare(r, &OnePoint(0), shape, || true));
        r.set_u32(VIEW, CAMERA);
        store_basis(r, CAMERA + 40, UNIT);
        store_basis(r, IDENTITY, UNIT);
        shape.set_basis(r, UNIT);
        shape.set_origin(r, [0, 0, 65536]);
        r.set_u16(0x48b8c8 + 2048, 32768);
        r.set_u32(MODEL + 52, MODEL + 64);
        r.set_u32(MODEL + VERTICES, MODEL + 96);
        r.set_u32(MODEL + NORMAL_FRAMES, MODEL + 96);
        r.set_u32(MODEL + 100, BLOCK);
        r.set_u32(BLOCK, 1);
        r.set_u16(BLOCK + 4, 1);
        r.set_u16(BLOCK + 6, (-2i16) as u16);
        r.set_u16(BLOCK + 8, 3);
        r.set_u32(MODEL_POINTS, POINTS);
        r.set_u32(MODEL_CLIP, CLIPS);
        r.set_u16(POINTS + 6, 601);
        assert!(prepare(r, &OnePoint(1), shape, || false));
        assert_eq!(r.u32(NORMALS), BLOCK + 4);

        r.set_u32(MODEL + FEATURES, ARTICULATED);
        r.set_u32(MODEL + crate::catalogue::models::HIERARCHY, PART);
        r.set_u8(PART, 1);
        r.set_u8(PART + 2, 1);
        r.set_u8(PART + 4, 1);
        r.set_u8(PART + 7, 0xbf);
        r.set_u16(PART + 8, 10);
        assert!(prepare(r, &OnePoint(11), shape, || false));
        assert_eq!(r.u32(NORMALS), NORMAL_DATA);
        assert_eq!(packed(r, NORMAL_DATA), [1, -2, 3]);

        r.set_u16(MOTION, 5);
        pieces(r, &OnePoint(16), shape, MOTION);
        assert_eq!(vector(r, INSTANCE + 40), [0, 0, 65536]);
        set_uv(r, 0x124, 0x12);
        assert_eq!(r.u16(UV_SHIFT), 0x1324);
    });
}
