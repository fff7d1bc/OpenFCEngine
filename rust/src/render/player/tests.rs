use super::*;
use crate::{records::fixture, render::effects::Projection};
use core::cell::Cell;

const PROXY: u32 = 0x501000;
const PILOT: u32 = 0x502000;
const PLAYER: u32 = 0x503000;
const GUN_MODEL: u32 = PLAYER + GUN;
const BODY: u32 = 0x500200;
const CLIP: u32 = 0x500300;
const PACKETS: u32 = 0x500400;
const CAMERA: u32 = 0x500800;

#[test]
fn transformations_show_both_sets_of_parts_until_the_endpoint() {
    assert_eq!(groups(0), [3, 5]);
    assert_eq!(groups(65536), [5, 11]);
    for value in [1, 32768, 65537, u32::MAX] {
        assert_eq!(groups(value), [7, 15]);
    }
}

struct Lights {
    first: i32,
    presented: Cell<usize>,
    sockets: Cell<u32>,
    lights: Cell<u32>,
}

impl Scene for Lights {
    fn uv(&self, _: Records<'_>, shifts: (u8, u8)) {
        assert_eq!(
            shifts,
            match self.presented.get() {
                0 => (77, 31),
                4 => (0, 0),
                _ => unreachable!(),
            }
        );
    }
    fn present(&self, _: Records<'_>, shape: Shape, owner: Actor, groups: u8) {
        let models = [
            (PILOT + 40, PILOT, 7),
            (PROXY + 40, PROXY, 15),
            (PLAYER + LEFT, PROXY, 1),
            (PLAYER + RIGHT, PROXY, 1),
            (GUN_MODEL, PROXY, 1),
        ];
        let i = self.presented.get();
        assert_eq!((shape.key(), owner.key(), groups), models[i]);
        self.presented.set(i + 1);
    }
    fn random(&self) -> u32 {
        unreachable!()
    }
    fn socket(&self, _: Records<'_>, _: Shape, slot: u32) -> Vec3 {
        assert_eq!(slot, self.sockets.get());
        self.sockets.set(slot + 1);
        [0, 0, if slot == 0 { self.first } else { 65536 }]
    }
}
impl Projection for Lights {
    fn points(&self, _: Records<'_>, _: &mut [[i16; 3]], _: &mut [u8]) {}
    fn mesh(&self, _: Records<'_>, _: u32, _: u32, _: u32) {
        unreachable!()
    }
}
impl Lighting for Lights {
    fn margin(&self) -> i32 {
        unreachable!()
    }
    fn emit(&self, kind: Light, point: Vec3, radius: i32, colour: u32) {
        assert_eq!((kind, point, radius), (Light::Beacon, [0, 0, 65536], 0));
        self.lights.set(colour);
    }
    fn trail(&self, _: Records<'_>, _: u32, _: Vec3, _: u32, _: u32) {
        unreachable!()
    }
}

#[test]
fn a_clipped_first_socket_skips_the_half_cycle_but_a_shallow_fan_does_not() {
    fixture(0x480000, 0xa0000, |r| {
        r.set_u32(PROXY + 180, PILOT);
        r.set_u32(PILOT + pilots::BLOCK, PLAYER);
        r.set_u16(PILOT + 146, 0x554d);
        r.set_u32(PLAYER + BLEND, 65537);
        r.set_u16(PLAYER + pilots::BLINK, 1);
        r.set_u8(PLAYER + pilots::MUZZLE, 255);
        r.set_u32(CLOCK, 380);
        r.set_u32(GUN_MODEL, BODY);
        r.set_u32(BODY + 8, CLIP);
        r.set_u8(CLIP + 12, 8);
        r.set_u8(CLIP + 13, 3);
        r.set_u8(BEACON_SOCKETS + 1, 1);
        r.set_u32(crate::camera::VIEW, CAMERA);
        r.set_u32(CAMERA + 40 + 8 * 4, 65536);
        for (first, level) in [(0, 47), (8192, 111)] {
            let scene = Lights {
                first,
                presented: Cell::new(0),
                sockets: Cell::new(0),
                lights: Cell::new(0),
            };
            r.set_u32(packet::CURSOR, PACKETS);
            draw(r, &scene, Actor::at(PROXY).unwrap());
            assert_eq!(scene.presented.get(), 5);
            assert_eq!(scene.sockets.get(), 2);
            assert_eq!(scene.lights.get(), level << 8);
            assert_eq!(r.u32(packet::CURSOR), PACKETS + 4 * packet::BYTES);
        }
    })
}
