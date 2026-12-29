use super::*;
use crate::{
    camera::VIEW,
    effects::ACTIVE,
    records::fixture,
    render::{
        effects::{Projection, frame},
        packet::BYTES,
    },
};
use std::cell::RefCell;

const CAMERA: u32 = 0x490000;
const LINK: u32 = 0x490100;
const MODEL: u32 = 0x490200;
const AFTER: u32 = 0x490300;
const CLOUD: u32 = 0x490400;
const CELL: u32 = 0x490500;
const GLOW: u32 = 0x490600;
const BASE: u32 = 0x491000;

#[derive(Debug, Eq, PartialEq)]
enum Event {
    Center(u32),
    Offset([u8; 2]),
    Model(u32, u8),
    Shadow(u32),
    Margin(u8),
    Flash(u32, u32),
    Light(Light, u32),
}

struct Display<'a>(Records<'a>, RefCell<Vec<Event>>);
impl Display<'_> {
    fn push(&self, event: Event) {
        self.1.borrow_mut().push(event);
    }
}
impl Projection for Display<'_> {
    fn points(&self, _: Records<'_>, _: &mut [[i16; 3]], masks: &mut [u8]) {
        masks.fill(0xc0);
    }
    fn mesh(&self, _: Records<'_>, _: u32, _: u32, _: u32) {
        unreachable!()
    }
}
impl Lighting for Display<'_> {
    fn margin(&self) -> i32 {
        0
    }
    fn emit(&self, kind: Light, _: Vec3, _: i32, colour: u32) {
        self.push(Event::Light(kind, colour));
    }
    fn trail(&self, _: Records<'_>, _: u32, _: Vec3, _: u32, _: u32) {
        unreachable!()
    }
}
impl Scene for Display<'_> {
    fn center(&self, _: Records<'_>, slot: u32) -> Vec3 {
        self.push(Event::Center(slot));
        [0; 3]
    }
    fn shifts(&self, _: Records<'_>, uv: [u8; 2]) {
        self.push(Event::Offset(uv));
    }
    fn model(&self, _: Records<'_>, model: u32, attributes: &mut u32, groups: u8) {
        self.push(Event::Model(model, groups));
        assert_eq!(*attributes, 0);
        self.0.set_u16(LINK + 64, 0);
        self.0.set_u32(LINK + links::SOURCE, AFTER);
        self.0.set_u32(ACTIVE + 4 * Bucket::Cloud as u32, CLOUD);
    }
    fn shadow(&self, _: Records<'_>, model: u32) {
        self.push(Event::Shadow(model))
    }
    fn cloud(&self, _: Records<'_>, owner: u32, cell: u32, point: [i16; 3], flag: u8) {
        assert_eq!((owner, cell, point), (CLOUD, CELL, [2560, 0, 500]));
        self.push(Event::Margin(flag));
        self.0.set_u8(owner + cloud::DRAW, 16 | 32);
    }
    fn glow(&self, _: Records<'_>, _: u32, _: [i16; 3]) -> u32 {
        BASE
    }
    fn flash_depth(&self, _: Records<'_>, first: u32, end: u32, _: u32, _: i16) {
        self.push(Event::Flash(first, end));
    }
    fn fragment_depth(&self, _: Records<'_>, _: u32, _: u32, _: &[[i16; 3]; 5], _: u32) {
        unreachable!()
    }
}

fn setup(r: Records<'_>) -> Display<'_> {
    r.set_u32(VIEW, CAMERA);
    for i in 0..3 {
        r.set_u32(CAMERA + 40 + 16 * i, 65536);
    }
    r.set_u32(CURSOR, BASE);
    Display(r, RefCell::new(Vec::new()))
}

#[test]
fn the_model_updates_both_its_own_shadow_and_the_following_cloud_pass() {
    fixture(0x480000, 0xa0000, |r| {
        let view = setup(r);
        r.set_u32(links::ATTACHMENTS, LINK);
        r.set_u32(LINK + links::SOURCE, MODEL);
        r.set_u8(LINK + links::FLAGS, links::OWNS_MODEL);
        r.set_u16(LINK + 64, 0x0b05);
        r.set_u8(LINK + links::GROUPS, 3);
        r.set_u8(AFTER + DRAW_FLAGS, 16);
        r.set_u32(CLOUD + cloud::ACTIVE, CELL);
        r.set_u8(CLOUD + cloud::DRAW, 8);
        r.set_u32(CLOUD + 48, 8000);
        r.set_u32(CELL, CELL + 28);
        r.set_u16(CELL + cloud::POINT, 2560);
        r.set_u16(CELL + 28 + cloud::POINT, 2559);
        frame(r, &view, 1);
        assert_eq!(
            view.1.into_inner(),
            [
                Event::Center(1),
                Event::Offset([5, 11]),
                Event::Model(MODEL, 3),
                Event::Shadow(AFTER),
                Event::Margin(8)
            ]
        );
        assert_eq!(r.u32(CURSOR), BASE + BYTES);
        assert_eq!((r.u8(BASE + BLEND), r.u8(BASE + COMMAND)), (2, 0x3d));
        assert_eq!(r.u16(Packet(BASE).xy(1)), 1);
    });
}

#[test]
fn a_split_shell_with_a_dark_center_uses_the_rendered_rim_in_either_view() {
    fixture(0x480000, 0xa0000, |r| {
        let view = setup(r);
        r.set_u32(center::CURRENT, AFTER);
        r.set_u8(AFTER + 22, class::SPLIT);
        r.set_u32(LINK + 4, AFTER);
        r.set_u32(ACTIVE + 4 * Bucket::Glow as u32, GLOW);
        r.set_u32(GLOW + ATTACHMENT, LINK);
        r.set_u32(GLOW + POSE + 44, 32000);
        r.set_u32(GLOW + 120, 0xff);
        r.set_u32(GLOW + 124, 0xabcd0000);
        r.set_u8(GLOW + 142, 4);
        frame(r, &view, 0);
        r.set_u32(GLOW + POSE + 36, 32000);
        r.set_u32(Packet(BASE).colour(1), 0xabcd1234);
        frame(r, &view, 0);
        assert_eq!(
            view.1.into_inner(),
            [
                Event::Flash(BASE, BASE + 4 * BYTES),
                Event::Light(Light::Glow, 0xabcd0000),
                Event::Light(Light::WideGlow, 0xabcd1234)
            ]
        );
        assert_eq!(r.u32(CURSOR), BASE + 4 * BYTES);
    });
}

#[test]
fn cloud_cells_use_all_size_and_blend_codes() {
    fixture(0x500000, 65536, |r| {
        let key = 0x500000;
        for value in 0..=u16::MAX {
            r.set_u16(key + cloud::AGE_SIZE, value);
            assert_eq!(u16::from(cell_size(r, key)), (value / 8192).max(1));
        }
        for mode in 0..=u8::MAX {
            r.set_u8(key + cloud::DRAW, mode);
            let expected = match mode & 48 {
                16 | 48 => 2,
                32 => 3,
                _ => 1,
            };
            assert_eq!(cell_blend(r, key), expected);
        }
    });
}
