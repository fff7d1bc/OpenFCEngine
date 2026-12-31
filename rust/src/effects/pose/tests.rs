use super::*;
use crate::{random::Stream, records::fixture};

const PARENT: u32 = 0x490000;
const DEF: u32 = PARENT + 128;
const LINK: u32 = DEF + 128;
const MODEL: u32 = LINK + 128;
const ASSET: u32 = MODEL + 128;
const SOCKETS: u32 = ASSET + 128;
const OUTPUT: u32 = SOCKETS + 128;

fn scene(run: impl FnOnce(Records<'_>)) {
    fixture(0x480000, 0x30000, |r| {
        for i in 0..3 {
            r.set_u32(IDENTITY + 16 * i, 65536);
        }
        run(r);
    });
}

// A destination in the same record image can overlap the parent's pose.
// Width and selector belong to the caller even when the words overlap.
struct Output<'a> {
    r: Records<'a>,
    words: u32,
    width: u16,
    selector: u8,
    options: Option<[u8; 74]>,
}

impl<'a> Output<'a> {
    fn new(r: Records<'a>) -> Self {
        Self {
            r,
            words: OUTPUT,
            width: 0,
            selector: 0,
            options: None,
        }
    }
}

impl Placement for Output<'_> {
    fn word(&self, i: usize) -> i32 {
        self.r.u32(self.words + 4 * i as u32) as i32
    }
    fn put(&mut self, i: usize, word: i32) {
        self.r.set_u32(self.words + 4 * i as u32, word as u32);
    }
    fn width(&self) -> u16 {
        self.width
    }
    fn set_width(&mut self, value: u16) {
        self.width = value;
    }
    fn selector(&self) -> u8 {
        self.selector
    }
    fn set_selector(&mut self, value: u8) {
        self.selector = value;
    }
    fn option(&self, i: usize) -> Option<u8> {
        self.options.as_ref().map(|v| v[i])
    }
}

#[test]
fn a_ribbon_follows_its_owner_then_the_link_then_the_private_model() {
    scene(|r| {
        initialize(r, PARENT, DEF);
        assert_eq!(source_pose(r, PARENT), PARENT + POSE);
        r.set_u32(PARENT + ATTACHMENT, LINK);
        assert_eq!(source_pose(r, PARENT), LINK + 4);
        r.set_u32(LINK + links::SOURCE, MODEL);
        assert_eq!(source_pose(r, PARENT), MODEL + 4);
    });
}

#[test]
fn inheriting_keeps_the_selector_and_reads_each_word_after_the_previous_store() {
    scene(|r| {
        r.set_u32(PARENT + POSE + 36, 123);
        r.set_u16(PARENT + WIDTH, 67);
        r.set_u8(DEF + 50, 8);
        let mut out = Output::new(r);
        out.selector = 23;
        refresh(r, DEF, PARENT, 0, &mut out);
        assert_eq!((out.word(9), out.width, out.selector), (123, 67, 23));

        r.set_u32(PARENT + POSE, 19);
        r.set_u16(PARENT + WIDTH, 123);
        out.words = PARENT + POSE + 4;
        out.selector = 77;
        refresh(r, DEF, PARENT, 0, &mut out);
        assert_eq!((out.width, out.selector), (123, 77));
        for i in 1..=12 {
            assert_eq!(r.u32(PARENT + POSE + 4 * i), 19);
        }
    });
}

fn articulated_model(r: Records<'_>) {
    r.set_u32(MODEL, ASSET);
    r.set_u16(MODEL + 72, 1);
    r.set_u32(ASSET + 12, 0x0200_0000);
    r.set_u32(ASSET + 56, SOCKETS);
    r.set_u32(SOCKETS, 2);
    r.set_u16(SOCKETS + 20, 7);
    r.set_u16(SOCKETS + 28, 44);
}

#[test]
fn only_an_alternate_rigid_socket_draws_a_random_vertex() {
    scene(|r| {
        random::seed(1337);
        let mut expected = random::snapshot();
        r.set_u32(MODEL + 52, 47);
        socket(r, MODEL, 0, true, |i, v| {
            r.set_u32(MODEL + 56 + 4 * i as u32, v as u32)
        });
        assert_eq!(r.u32(MODEL + 64), 47);

        const FRAME: u32 = OUTPUT + 128;
        const VERTICES: u32 = FRAME + 128;
        const BOUNDS: u32 = VERTICES + 128;
        r.set_u32(MODEL, ASSET);
        r.set_u16(MODEL + 72, 1);
        r.set_u32(ASSET + 28, FRAME);
        r.set_u32(FRAME + 8, VERTICES);
        r.set_u32(VERTICES, 3);
        r.set_u8(ASSET + 49, 2);
        r.set_u16(VERTICES + 20, (-15i16) as u16);
        let point = |selector, alternate| {
            let mut xyz = [i32::MIN; 3];
            socket(r, MODEL, selector, alternate, |i, v| xyz[i] = v);
            xyz
        };
        assert_eq!(point(1, false), [-240, 0, 0]);
        r.set_u8(ASSET + 49, 255);
        assert_eq!(point(1, false), [0; 3]);
        r.set_u32(ASSET + 52, BOUNDS);
        r.set_u16(BOUNDS + 24, 123);
        assert_eq!(point(255, false), [123 * 16, 0, 0]);
        assert_eq!(random::snapshot(), expected);

        let index = ((expected.take(Stream::Secondary) & 4095) * 3) >> 12;
        assert_eq!(point(0, true)[0], if index == 2 { -240 } else { 0 });
        assert_eq!(random::snapshot(), expected);

        // Any valid selector uses the first socket of the chosen frame.
        articulated_model(r);
        assert_eq!(point(1, true), [7 * 16, 0, 0]);
        assert_eq!(point(2, true), [0; 3]);
        assert_eq!(random::snapshot(), expected);
    });
}

#[test]
fn placement_overrides_select_position_scale_and_socket_independently() {
    scene(|r| {
        let mut out = Output::new(r);
        r.set_u8(DEF + 30, 255);
        r.set_u8(PARENT + SELECTOR, 2);
        let mut options = [0; 74];
        options[73] = 5;
        options[..4].copy_from_slice(&512i32.to_le_bytes());
        options[16..20].copy_from_slice(&371i32.to_le_bytes());
        out.options = Some(options);
        refresh(r, DEF, PARENT, 0, &mut out);
        assert_eq!((out.width, out.selector), (32, 2));
        assert_eq!((out.word(9), out.word(0)), (371, 65536));

        articulated_model(r);
        options[73] = 32;
        options[72] = 1;
        out.options = Some(options);
        r.set_u32(LINK + links::SOURCE, MODEL);
        r.set_u16(LINK + 60, 800);
        r.set_u32(MODEL + 40, 11);
        r.set_u8(DEF + 4, 0x57);
        r.set_u16(DEF + 52, (-2048i16) as u16);
        refresh(r, DEF, PARENT, LINK, &mut out);
        assert_eq!(
            (out.width, out.selector, out.word(9)),
            (400, 1, 11 + 7 * 16)
        );
        out.options = None;
        refresh(r, DEF, 0, 0, &mut out);
        assert_eq!((out.width, out.selector, out.word(9)), (256, 255, 0));
        r.set_u16(DEF + 52, 0);
        refresh(r, DEF, 0, 0, &mut out);
        assert_eq!(out.width, 0);
    });
}

#[test]
fn negative_radial_and_axis_angles_consume_four_primary_draws() {
    scene(|r| {
        random::seed(1337);
        for i in 0..=1024 {
            r.set_u16(0x48b8c8 + 2 * i, (i * 32) as u16);
        }
        r.set_u8(DEF + 4, 0x5c);
        r.set_u16(DEF + 24, (-6i16) as u16);
        r.set_u16(DEF + 26, (-1024i16) as u16);
        r.set_u16(DEF + 28, 10);
        r.set_u16(DEF + 60, (-32i16) as u16);
        r.set_u16(DEF + 62, (-2048i16) as u16);
        let mut expected = random::snapshot();
        for _ in 0..4 {
            expected.take(Stream::Primary);
        }
        refresh(r, DEF, 0, 0, &mut Output::new(r));
        assert_eq!(random::snapshot(), expected);
    });
}

#[test]
fn a_successor_starts_with_no_negative_delay_and_an_identity_pose() {
    scene(|r| {
        r.set_u32(DEF + 32, 65536);
        r.set_u32(DEF + 36, (-65536i32) as u32);
        r.set_u8(DEF + 21, 1);
        r.set_u16(DEF + 42, 4096);
        initialize(r, PARENT, DEF);
        assert_eq!(r.u16(PARENT + DELAY), 0);
        assert_eq!(r.u16(PARENT + DURATION), 300);
        assert_eq!(r.u16(PARENT + REPEAT_TIMER), 300);
        assert_eq!(r.u32(PARENT + POSE), 65536);
    });
}

#[test]
fn a_position_only_anchor_preserves_the_last_rotation() {
    scene(|r| {
        let pose = PARENT + POSE;
        r.set_u32(pose, 65536);
        r.set_u32(pose + 36, 123);
        r.set_u32(LINK + 40, 321);
        assert_eq!(anchor(r, 0, 256, false, LINK, pose), ANCHOR);
        assert_eq!(r.u32(ANCHOR + 36), 444);
        r.set_u32(LINK + 4, 32768);
        r.set_u32(LINK + 40, 100);
        assert_eq!(anchor(r, 0, 0, true, LINK, pose), pose);
        assert_eq!(anchor(r, 0, 256, true, LINK, pose), ANCHOR);
        assert_eq!((r.u32(ANCHOR), r.u32(ANCHOR + 36)), (32768, 223));
        r.set_u32(LINK + 4, 0);
        r.set_u32(LINK + 40, 42);
        assert_eq!(anchor(r, LINK, 256, false, 0, pose), ANCHOR);
        assert_eq!((r.u32(ANCHOR), r.u32(ANCHOR + 36)), (32768, 165));
    });
}

#[test]
fn every_family_selects_its_own_width_including_signed_clouds() {
    scene(|r| {
        let mut out = Output::new(r);
        r.set_u16(DEF + 52, 1);
        r.set_u16(DEF + 54, 2);
        r.set_u16(DEF + 76, 3);
        r.set_u8(DEF + 80, 0x80);
        r.set_u16(LINK + 60, 0x4000);
        for kind in 0..=u8::MAX {
            r.set_u8(DEF + 4, kind);
            refresh(r, DEF, 0, LINK, &mut out);
            let expected = match kind {
                0x57..=0x59 => 1,
                0x5c => 3,
                0x5d => 2,
                0x5e => 512,
                _ => 0x4000,
            };
            assert_eq!(out.width, expected);
        }
    });
}
