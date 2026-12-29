//! Effects share the active camera. Their range test uses a separate
//! eye, which can follow the activation guide instead of the player.
use crate::{
    camera::View,
    contacts::{basis, vector},
    geometry::{Pose, Vec3, folded_length, rotate},
    records::Records,
};
use core::array::from_fn;

mod beam;
pub(super) mod pass;
pub use pass::{Scene, frame};
mod dome;
mod ribbon;
mod trail;
#[cfg(all(feature = "module-tests", not(test)))]
pub use beam::strokes;
pub use beam::{bolts, strands};
pub use ribbon::ribbons;

mod ring;
pub use dome::pulses;
pub use ring::rings;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(i32)]
pub enum Light {
    Flash = 0,
    Beacon = 1,
    Glow = 2,
    WideGlow = 3,
    Trail = 4,
    Flame = 5,
    Burn = 6,
    Laser = 7,
    Electric = 8,
}

pub trait Lighting: Projection {
    fn margin(&self) -> i32;
    fn emit(&self, kind: Light, position: Vec3, radius: i32, colour: u32);
    fn trail(&self, r: Records<'_>, owner: u32, tip: Vec3, colour: u32, first: u32);
}

pub trait Projection {
    fn point(&self, r: Records<'_>, point: &mut [i16; 3]) -> u8 {
        let mut mask = [0];
        self.points(r, core::slice::from_mut(point), &mut mask);
        mask[0]
    }

    fn points(&self, r: Records<'_>, points: &mut [[i16; 3]], masks: &mut [u8]);
    fn mesh(&self, r: Records<'_>, points: u32, masks: u32, count: u32);
}

pub(crate) fn in_range(position: Vec3, eye: Vec3, radius: i32) -> bool {
    let relative = from_fn(|i| position[i].wrapping_sub(eye[i]));
    folded_length(relative).wrapping_sub(radius) < 0x20000
}

pub(crate) fn camera(r: Records<'_>, position: Vec3, axes: Option<u32>) -> Pose {
    let delta = View::relative(r, position);
    let matrix = View::rotation(r);
    let origin = rotate(&matrix, delta);
    let basis = axes.map_or(matrix, |key| {
        basis(r, key).map(|column| rotate(&matrix, column))
    });
    Pose { origin, basis }
}

pub(crate) fn project_local(view: &Pose, packed: Vec3) -> [i16; 3] {
    view.packed_point(packed).map(|axis| axis as i16)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{
        camera::VIEW,
        effects::{
            POSE, WIDTH,
            ring::{DIVISIONS, OPTIONS},
        },
        records::fixture,
        render::packet::{BYTES, CURSOR},
        terrain::level::SHEETS,
    };
    use core::cell::Cell;

    #[derive(Default)]
    struct Display {
        meshes: Cell<u32>,
    }

    impl Projection for Display {
        fn points(&self, _: Records<'_>, points: &mut [[i16; 3]], masks: &mut [u8]) {
            assert_eq!(points.len(), 6);
            for (i, p) in points.iter_mut().enumerate() {
                *p = [i as i16, 30 + i as i16, 512 + (i as i16) * 4];
            }
            masks.fill(0xc0);
        }
        fn mesh(&self, _: Records<'_>, _: u32, _: u32, count: u32) {
            assert_eq!(count, 16);
            self.meshes.set(self.meshes.get() + 1);
        }
    }

    const CAMERA: u32 = 0x490000;
    const OWNER: u32 = 0x490400;
    const BASE: u32 = 0x491000;

    #[test]
    fn inner_texture_sorts_at_the_segment_count_and_outer_uses_its_own_corners() {
        fixture(0x480000, 0xa0000, |r| {
            r.set_u32(VIEW, CAMERA);
            r.set_u32(CURSOR, BASE);
            r.set_u32(SHEETS + 20, 0x490700);
            r.set_u32(OWNER + POSE + 44, 100000);
            r.set_u16(OWNER + WIDTH, 1024);
            r.set_u16(OWNER + DIVISIONS, 24);
            r.set_u16(OWNER + OPTIONS, 1 | 16 | 1024);
            rings(r, &Display::default(), OWNER, [0; 3]);
            assert_eq!(r.u32(CURSOR), BASE + 3 * 2 * 2 * BYTES);
            assert_eq!(r.u32(BASE), 3);
            assert_eq!(r.u32(BASE + BYTES), 268);
        });
    }

    #[test]
    fn each_view_spends_one_positive_flash_count_only() {
        fixture(0x480000, 0xa0000, |r| {
            r.set_u32(VIEW, CAMERA);
            r.set_u32(0x4a2c98, OWNER);
            r.set_u32(OWNER, BASE);
            r.set_u8(OWNER + 82, 1);
            r.set_u8(OWNER + 430, 2);
            r.set_u32(BASE, BASE + 64);
            r.set_u32(BASE + 16, BASE + 128);
            r.set_u16(BASE + 10, 1);
            let display = Display::default();
            for draws in [1, 0, 0] {
                pulses(r, &display);
                assert_eq!(r.u8(OWNER + 430), draws);
            }
            r.set_u8(OWNER + 430, 255);
            pulses(r, &display);
            assert_eq!(r.u8(OWNER + 430), 255);
            assert_eq!(display.meshes.get(), 4);
        });
    }
}

#[cfg(test)]
mod lines {
    use super::*;
    use crate::render::packet::Packet;
    use crate::{
        camera::VIEW,
        records::fixture,
        render::packet::{BYTES, CURSOR},
    };
    use core::cell::Cell;

    #[derive(Default)]
    struct Display {
        lights: Cell<usize>,
        tips: Cell<usize>,
    }
    impl Projection for Display {
        fn points(&self, _: Records<'_>, _: &mut [[i16; 3]], masks: &mut [u8]) {
            masks.fill(0xc0);
        }
        fn mesh(&self, r: Records<'_>, points: u32, masks: u32, count: u32) {
            for i in 0..count {
                r.set_u16(points + 8 * i, 320 + 2 * i as u16);
                r.set_u16(points + 8 * i + 2, 480 + 4 * i as u16);
                r.set_u16(points + 8 * i + 4, 2000);
                r.set_u8(masks + i, 0xc0);
            }
        }
    }
    impl Lighting for Display {
        fn margin(&self) -> i32 {
            0
        }
        fn emit(&self, kind: Light, position: Vec3, radius: i32, colour: u32) {
            assert_eq!(kind, Light::Laser);
            assert_eq!(position, [1600, 1120, 32000]);
            assert_eq!((radius, colour), (0, 0x76543210));
            self.lights.set(self.lights.get() + 1);
        }
        fn trail(&self, _: Records<'_>, _: u32, _: Vec3, _: u32, _: u32) {
            self.tips.set(self.tips.get() + 1);
        }
    }
    const CAMERA: u32 = 0x490000;
    const OWNER: u32 = 0x490400;
    const SLOT: u32 = 0x490800;
    const SOURCE: u32 = 0x490900;
    const BASE: u32 = 0x491000;
    fn setup(r: Records<'_>) {
        r.set_u32(VIEW, CAMERA);
        for i in 0..3 {
            r.set_u32(CAMERA + 40 + 16 * i, 65536);
        }
        r.set_u32(CURSOR, BASE);
    }
    #[test]
    fn four_bolt_faces_share_one_light() {
        fixture(0x480000, 0xa0000, |r| {
            setup(r);
            let d = Display::default();
            r.set_u32(0x4a2aa4, OWNER);
            for (i, c) in [800, 640, 32000, 2400, 1600, 32000].into_iter().enumerate() {
                r.set_u32(OWNER + 16 + 4 * i as u32, c);
            }
            r.set_u32(OWNER + 64, 0x76543210);
            bolts(r, &d, [0; 3]);
            assert_eq!(r.u32(CURSOR), BASE + 4 * BYTES);
            assert_eq!(d.lights.get(), 1);
        });
    }
    #[test]
    fn long_unlit_strokes_share_a_batch_endpoint_without_dropping_an_edge() {
        fixture(0x480000, 0xa0000, |r| {
            setup(r);
            let d = Display::default();
            r.set_u32(0x4a2ab0, OWNER);
            r.set_u16(OWNER + 12, 1);
            r.set_u32(OWNER + 16, SLOT);
            r.set_u32(SLOT, SOURCE);
            r.set_u16(SLOT + 8, 101);
            for i in 0..102 {
                r.set_u32(SOURCE + 12 * i, 16 * i);
                r.set_u32(SOURCE + 12 * i + 4, 16 * i);
                r.set_u32(SOURCE + 12 * i + 8, 32000);
            }
            strands(r, &d, [0; 3]);
            assert_eq!(r.u32(CURSOR), BASE + 101 * BYTES);
            assert_eq!(d.lights.get(), 0);
            assert_eq!(r.u16(Packet(BASE + 99 * BYTES).xy(0)), 99);
        });
    }
    #[test]
    fn split_tip_reports_one_light_and_a_draining_single_leaf_reports_none() {
        fixture(0x480000, 0xa0000, |r| {
            setup(r);
            let d = Display::default();
            r.set_u32(OWNER + 104, SLOT);
            r.set_u16(OWNER + 142, 4);
            ribbons(r, &d, OWNER, [0; 3]);
            assert_eq!((r.u32(CURSOR), d.tips.get()), (BASE + 2 * BYTES, 1));
            r.set_u16(OWNER + 142, 0x2004);
            ribbons(r, &d, OWNER, [0; 3]);
            assert_eq!((r.u32(CURSOR), d.tips.get()), (BASE + 2 * BYTES, 1));
        });
    }
}
