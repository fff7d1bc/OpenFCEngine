use super::*;
use crate::{
    contacts::BASIS,
    mission::level::{MODEL_CLIP, MODEL_POINTS},
    records::fixture,
    render::packet,
};

const INSTANCE: u32 = 0x4ab000;
const MODEL: u32 = INSTANCE + 80;
const COMMAND: u32 = INSTANCE + 256;
const VERTICES: u32 = INSTANCE + 512;
const CLIPS: u32 = INSTANCE + 768;
const MATERIAL: u32 = INSTANCE + 1024;
const PARAMS: u32 = INSTANCE + 1280;
const SELECTION: u32 = INSTANCE + 1536;
const DEST: u32 = INSTANCE + 2048;

#[derive(Default)]
struct View {
    attempts: u32,
    faces: u32,
    fans: u32,
    full: bool,
}

impl Output for View {
    fn room(&mut self, _: Records<'_>) -> bool {
        self.attempts += 1;
        !self.full
    }
    fn face(&mut self, p: Packet, depths: [i32; 4], bias: i32) {
        assert_eq!(p.0, DEST);
        assert_eq!(depths, [1024, 1025, 1026, 1026]);
        assert_eq!(bias, 256);
        self.faces += 1;
    }
    fn fan_room(&mut self, cap: u32) -> bool {
        assert_eq!(cap, 4);
        self.fans += 1;
        true
    }
}

fn setup(r: Records<'_>) -> Shape {
    r.set_u32(INSTANCE, MODEL);
    r.set_u32(MODEL + LINKS, COMMAND - 4);
    r.set_u32(COMMAND - 4, 1);
    r.set_u32(COMMAND, 0x300 | 3);
    r.set_u32(COMMAND + 4, 0x020100);
    r.set_u32(MODEL + MATERIALS, MATERIAL);
    r.set_u32(MODEL + RADII, PARAMS - 4);
    r.set_u32(PARAMS, PARAMS);
    r.set_u16(PARAMS + 4, 77);
    r.set_u32(MODEL_POINTS, VERTICES);
    r.set_u32(MODEL_CLIP, CLIPS);
    r.set_u32(packet::CURSOR, DEST);
    r.set_u32(VERTICES + 8, 100);
    r.set_u32(VERTICES + 16, 100 << 16);
    for i in 0..3 {
        r.set_u16(VERTICES + 4 + 8 * i, 1024 + i as u16);
        r.set_u8(CLIPS + i, if i == 0 { 0x40 } else { 0x80 });
    }
    Shape::at(INSTANCE)
}

#[test]
fn group_and_reverse_piece_bits_run_before_visibility_or_allocation() {
    fixture(0x480000, 0xa0000, |r| {
        let shape = setup(r);
        let mut view = View::default();
        submit(r, &mut view, shape, 2, false, None);
        submit(r, &mut view, shape, 1, false, Some(SELECTION));
        assert_eq!(view.attempts, 0);
        r.set_u32(SELECTION, 2);
        view.full = true;
        submit(r, &mut view, shape, 1, false, Some(SELECTION));
        view.full = false;
        r.set_u8(CLIPS, 0x41);
        submit(r, &mut view, shape, 1, false, None);
        assert_eq!(r.u32(packet::CURSOR), DEST);
        r.set_u8(CLIPS, 0x40);
        submit(r, &mut view, shape, 1, false, Some(SELECTION));
        assert_eq!((view.attempts, view.faces), (3, 1));
        assert_eq!(r.u32(DEST), 768);
        assert_eq!(r.u32(packet::CURSOR), DEST + 56);
        assert_eq!(command_bit(SELECTION, 32), Some((SELECTION + 4, 1)));
        assert_eq!(command_bit(SELECTION, 255), Some((SELECTION + 28, 1 << 31)));
        assert_eq!(command_bit(SELECTION, 256), None);
    });
}

#[test]
fn a_flagged_fan_never_duplicates_a_material_layer() {
    fixture(0x480000, 0xa0000, |r| {
        let shape = setup(r);
        let mut view = View::default();
        r.set_u32(COMMAND, 0x0004_8800);
        submit(r, &mut view, shape, 1, false, None);
        assert_eq!(view.fans, 1);
        assert_eq!(r.u32(packet::CURSOR), DEST + 4 * packet::BYTES);
        assert_eq!(r.u32(DEST), 1024 - 256);
        assert_eq!(r.u8(DEST + packet::COMMAND), 0x5b);
        assert_eq!(r.u32(DEST + packet::COLOUR), 0x020100);
    });
}

#[test]
fn a_reflection_precedes_the_surface_and_copies_only_its_geometry() {
    fixture(0x480000, 0xa0000, |r| {
        let shape = setup(r);
        let mut view = View::default();
        r.set_u8(INSTANCE + DRAW_FLAGS, 64);
        r.set_u32(crate::camera::VIEW, INSTANCE + 40);
        r.set_u32(crate::render::model::VERTEX_BASE, VERTICES);
        r.set_u32(NORMALS, VERTICES + 64);
        r.set_u32(0x4a2b58, INSTANCE + 4096);
        r.set_u32(0x50dc44, MATERIAL + 32);
        r.set_u32(COMMAND, 0x8303);
        r.set_u32(INSTANCE + BASIS, 65536);
        r.set_u32(DEST + 56 + packet::UV, 0x13572468);
        submit(r, &mut view, shape, 1, false, None);
        assert_eq!(view.faces, 1);
        assert_eq!(r.u32(packet::CURSOR), DEST + 112);
        assert_eq!(r.u8(DEST + packet::COMMAND), 0x83);
        assert_eq!(r.u8(DEST + 56 + packet::COMMAND), 0x23);
        assert_eq!(r.u16(DEST + packet::UV), 0xbd41);
        assert_eq!(r.u32(DEST + 56 + packet::UV), 0x13572468);
        assert_eq!(r.u32(DEST), r.u32(DEST + 56));
    });
}
