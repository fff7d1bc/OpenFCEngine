use super::*;
use crate::records::fixture;
mod colours;
mod commands;
mod materials;
mod polygons;

const SURFACE: u32 = 0x520000;
const SHEET: u32 = 0x530000;
const PALETTE: u32 = 0x540000;
const INVERSES: u32 = 0x560000;

pub(super) fn with_target(width: i32, height: i32, pitch: u32, f: impl FnOnce(Target<'_>)) {
    fixture(0x480000, 0x120000, |r| {
        let target = Target {
            buffers: None,
            records: r,
            pixels: SURFACE + 9,
            pitch,
            width,
            height,
            wide: true,
            palette: PALETTE,
            texture: SHEET,
            rows: 0,
        };
        r.set_u32(RECIP, INVERSES);
        r.set_u32(INVERSES + 16, 0x10000000);
        f(target);
    });
}

pub(super) fn blank(t: &Target<'_>, value: u8) {
    for k in SURFACE..t.pixels + t.pitch * t.height as u32 + 10 {
        t.records.set_u8(k, value);
    }
}

#[test]
fn short_buckets_clip_viewports_and_preserve_unaligned_packets() {
    with_target(8, 4, 20, |t| {
        let r = t.records;
        let first = INVERSES + 8193;
        let viewport_cmd = first + 8;
        let frame_cmd = viewport_cmd + 56;
        let point = frame_cmd + 56;
        r.set_u32(REQUEST, 4);
        r.set_u32(BACK_BITS, t.pixels);
        r.set_u32(BACK_PITCH, t.pitch);
        r.set_u8(RGB565, 1);
        r.set_u32(first, viewport_cmd);
        r.set_u32(viewport_cmd, frame_cmd);
        r.set_u32(frame_cmd, point);
        r.set_u8(viewport_cmd + 4, 8);
        r.set_u16(viewport_cmd + 40, 4);
        r.set_u16(viewport_cmd + 42, 3);
        r.set_u8(frame_cmd + 4, 16);
        r.set_u16(frame_cmd + 40, 1);
        r.set_u16(frame_cmd + 42, 1);
        r.set_u8(point + 4, 1);
        r.set_u8(point + 25, 127);
        r.set_u16(point + 40, 4);
        draw(r, first, 0).unwrap();
        assert_eq!(
            (r.u32(WIDTH), r.u32(HEIGHT), r.u32(FRAME)),
            (4, 3, t.address(1, 1))
        );
        assert_eq!(r.u16(point + 40), 1);
        assert_eq!(t.pixel(t.address(2, 1)), 0xf800);
        assert_eq!(t.pixel(t.address(3, 2)), 0xf800);
        assert_eq!(t.pixel(t.address(1, 1)), 0);
        // A non-RGB565 texture still fails even in an empty viewport.
        r.set_u8(RGB565, 0);
        r.set_u8(point + 4, 0x85);
        r.set_u8(point + 5, 3);
        assert!(draw(r, first, 0).is_err());
    });
}
