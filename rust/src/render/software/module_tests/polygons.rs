use super::super::commands::Corner;
use super::{Bounds, Face, Target, route, with_target};

const BASE: u32 = 0x2108;
fn rectangle(t: &Target<'_>, style: u8, blend: u8) -> Face {
    for i in 0..10 {
        t.put(t.pixels + 2 * i, BASE);
    }
    for (i, c) in [0, 0x003f, 0x07c0, 0xf800, 0xffff].into_iter().enumerate() {
        t.put(t.palette + 2 * i as u32, c);
    }
    Face {
        vertices: [(0, 0), (4, 0), (4, 2), (0, 2)].map(|(x, y)| Corner {
            x,
            y,
            u: x as u8,
            rgb: [128; 3],
            ..Default::default()
        }),
        style,
        blend,
        width: 4,
        height: 2,
        uv_scale: 65536.0,
        bounds: Bounds {
            count: 4,
            bottom: 2,
            ..Default::default()
        },
    }
}

fn paint(t: &Target<'_>, f: Face, format: u8) {
    f.draw(t, route(f.style, format, f.blend).unwrap());
}

fn pixels<const N: usize>(t: &Target<'_>, first: u32) -> [u32; N] {
    core::array::from_fn(|i| t.pixel(t.pixels + 2 * (first + i as u32)))
}

fn rows(t: &Target<'_>, values: [u32; 4]) {
    assert_eq!(pixels(t, 0), values);
    assert_eq!(pixels(t, 4), values);
    assert_eq!(pixels(t, 8), [BASE, BASE]);
}

#[test]
fn opaque_nibbles_start_one_pixel_late_even_on_the_last_row() {
    with_target(4, 2, 8, |t| {
        t.records.write_bytes(t.texture, &[0x12, 0x34]);
        paint(&t, rectangle(&t, 0x80, 0), 3);
        assert_eq!([pixels::<1>(&t, 0), pixels::<1>(&t, 9)], [[BASE], [BASE]]);
        for i in [1, 5] {
            assert_eq!(pixels(&t, i), [0x003f, 0x07c0, 0xf800, 0xffff]);
        }
        for blend in 0..4 {
            paint(&t, rectangle(&t, 0x88, blend), 3);
            rows(
                &t,
                match blend {
                    1 => [0x1093, 0x07c0, 0xf800, 0x8c53],
                    2 => [0x211f, 0x27c8, 0xf908, 0xffdf],
                    _ => [0x2100, 0x2008, 0x0108, 0],
                },
            );
        }
    });
}

#[test]
fn byte_indices_skip_zero_and_use_the_correct_marker() {
    with_target(4, 2, 8, |t| {
        t.records.write_bytes(t.texture, &[1, 2, 0, 4]);
        for (style, blend, want) in [
            (0xe0, 0, [0x1093, 0x07c0, BASE, 0x8c53]),
            (0xb0, 0, [0x001f, 0x07c0, BASE, 0xffdf]),
            (0xb8, 1, [0x1093, 0x07c0, BASE, 0x8c53]),
        ] {
            paint(&t, rectangle(&t, style, blend), 7);
            rows(&t, want);
        }
        let mut f = rectangle(&t, 0xe0, 0);
        f.bounds.top = -1;
        for (i, v) in f.vertices.iter_mut().enumerate() {
            let right = i == 1 || i == 2;
            v.x = if right { 6 } else { -2 };
            v.y = if i < 2 { -1 } else { 2 };
            v.u = if right { 8 } else { 0 };
            v.v = if i < 2 { 0 } else { 3 };
        }
        for row in [1, 2] {
            t.records
                .write_bytes(t.texture + row * 256 + 2, &[1, 2, 3, 4]);
        }
        paint(&t, f, 7);
        rows(&t, [0x1093, 0x07c0, 0xf800, 0x8c53]);
    });
}

#[test]
fn solid_tint_and_four_level_red_gradient() {
    with_target(4, 2, 8, |t| {
        paint(&t, rectangle(&t, 4, 0), 7);
        rows(&t, [0xffdf; 4]);
        for (blend, want) in [0, 0x8c53, 0xffdf, 0].into_iter().enumerate() {
            paint(&t, rectangle(&t, 12, blend as u8), 7);
            rows(&t, [want; 4]);
        }
        let mut f = rectangle(&t, 0x54, 0);
        for v in &mut f.vertices {
            v.rgb = [if v.x == 4 { 16 } else { 0 }, 8, 12];
        }
        paint(&t, f, 7);
        rows(&t, [0x0083, 0x0883, 0x1083, 0x1883]);
    });
}

#[test]
fn split_triangles_share_the_original_first_colour() {
    with_target(4, 2, 8, |t| {
        let mut f = rectangle(&t, 4, 0);
        f.vertices[1].y = 2;
        f.vertices[2].y = 0;
        f.vertices[0].rgb = [4, 8, 12];
        paint(&t, f, 7);
        assert_eq!(pixels(&t, 0), [BASE; 4]);
        assert_eq!(pixels(&t, 4), [0x883; 4]);
    });
}

#[test]
fn top_clip_advances_the_second_lit_edge_twice_in_x_only() {
    with_target(4, 2, 8, |t| {
        let mut f = rectangle(&t, 0xd8, 3);
        f.bounds = Bounds {
            first: 0,
            count: 3,
            top: -1,
            bottom: 1,
        };
        f.vertices[0].y = -1;
        f.vertices[1].y = 1;
        f.vertices[2].x = 0;
        f.vertices[2].y = 1;
        for v in &mut f.vertices[..3] {
            v.u = 0;
        }
        t.records.set_u8(t.texture, 1);
        paint(&t, f, 7);
        assert_eq!(pixels(&t, 0), [0x2100; 4]);
        assert_eq!(pixels(&t, 4), [BASE; 4]);
    });
}
