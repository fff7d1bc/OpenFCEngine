use super::super::{
    commands::{Bounds, Command, Corner, project},
    pixels::shade,
    primitives,
};
use super::{blank, with_target};

fn command(style: u8, xy: [(i16, i16); 4], rgb: [u8; 3]) -> Command {
    let mut cmd = Command {
        style,
        ..Default::default()
    };
    for (v, (x, y)) in cmd.corners.iter_mut().zip(xy) {
        v.x = x;
        v.y = y;
    }
    cmd.corners[0].rgb = rgb;
    cmd
}

#[test]
fn every_signed_coordinate_obeys_its_display_rounding_rule() {
    for x in i16::MIN..=i16::MAX {
        let n = i32::from(x);
        let q = n.div_euclid(4);
        let h = n.div_euclid(2);
        let expected = [
            n.div_euclid(8),
            (n + q).div_euclid(8),
            (n - q).div_euclid(4),
            n / 5,
            q,
            (n + q).div_euclid(4),
            (n + h).div_euclid(4),
            2 * n / 5,
            n / 2 - n.div_euclid(16),
            h,
            n,
        ];
        for (mode, want) in expected.into_iter().enumerate() {
            assert_eq!(project(n, mode as u32), want);
        }
    }
}

#[test]
fn shaded_bytes_and_luma_include_all_palette_endpoints() {
    for red in 0..=255u8 {
        assert_eq!(shade([red; 3]), [u32::from(red / 4).min(31); 3]);
        for green in 0..=255u8 {
            for blue in 0..=255u8 {
                let v = Corner {
                    rgb: [red, green, blue],
                    ..Default::default()
                };
                let total = u32::from(red) + u32::from(green) + u32::from(blue);
                assert_eq!(u32::from(v.luma()), (total * 5 + u32::from(green)) / 16);
            }
        }
    }
}

#[test]
fn lighting_changes_only_after_projection_accepts_the_geometry() {
    let mut p = command(
        0xb4,
        [(4, 2800), (80, -3), (12, -3), (40, 100)],
        [0, 64, 128],
    );
    p.palette = 0x10000;
    let b = p.prepare(4, true, 480).unwrap();
    assert_eq!(
        b,
        Bounds {
            first: 1,
            count: 4,
            top: -1,
            bottom: 480
        }
    );
    assert_eq!(
        (p.corners[0].y, p.corners[1].y, p.corners[2].x),
        (700, -1, 3)
    );
    assert_eq!((p.style, p.corners[0].level, p.palette), (0xa4, 64, 0xe000));
    let mut p = command(0xd3, [(0, 0), (16, 80), (32, 0), (0, 0)], [0, 64, 128]);
    p.palette = 0x8000;
    for (v, n) in p.corners[1..].iter_mut().zip([16, 255, 11]) {
        v.rgb = [n; 3];
    }
    p.prepare(4, true, 480).unwrap();
    assert_eq!((p.style, p.palette), (0xc3, 0x4000));
    assert_eq!(p.corners.map(|v| v.level), [64, 16, 255, 11]);
    let mut p = command(0x22, [(4, 44), (7, 16), (0, 0), (0, 0)], [0; 3]);
    p.corners[0].level = 255;
    let saved = p;
    assert!(p.prepare(4, false, 480).is_none());
    assert_eq!(p, saved);
    p.corners[1].x = 8;
    let b = p.prepare(4, false, 480).unwrap();
    assert_eq!((p.palette, b.first, b.top, b.bottom), (63 * 512, 1, 4, 11));
    let mut p = command(1, [(2560, 0), (0, 0), (0, 0), (0, 0)], [0; 3]);
    assert!(p.prepare(4, false, 480).is_none());
    p.corners[0].x = 2559;
    p.corners[0].y = 1920;
    assert!(p.prepare(4, false, 480).is_none());
    let mut p = command(3, [(0, 0), (3999, 100), (16, 200), (0, 0)], [0; 3]);
    assert!(p.prepare(4, false, 480).is_none());
    p.corners[1].x = 3998;
    p.prepare(4, false, 480).unwrap();
}

#[test]
fn sprite_uvs_wrap_independently_of_display_scale() {
    let origins = [-4, -5, -5, -5, -7, -9, -11, -11, -12, -14, -7];
    let widths = [7, 8, 10, 11, 14, 17, 21, 22, 24, 28, 7];
    for (mode, (origin, width)) in origins.into_iter().zip(widths).enumerate() {
        let mut p = command(0x85, [(-7, 0), (0, 0), (0, 0), (0, 0)], [0; 3]);
        p.corners[0].u = 252;
        p.corners[0].v = 253;
        p.corners[1].u = 7;
        p.corners[1].v = 7;
        let b = p.prepare(mode as u32, true, 12).unwrap();
        assert_eq!(
            b,
            Bounds {
                first: 0,
                count: 4,
                top: 0,
                bottom: i32::from(width).min(12)
            }
        );
        assert_eq!(
            p.corners.map(|v| (v.x, v.y)),
            [
                (origin, 0),
                (origin + width, 0),
                (origin + width, width),
                (origin, width)
            ]
        );
        assert_eq!(
            p.corners.map(|v| (v.u, v.v)),
            [(252, 253), (3, 253), (3, 4), (252, 4)]
        );
    }
    let mut p = command(0x86, [(-1, 2), (0, 0), (0, 0), (0, 0)], [0; 3]);
    p.corners[0].u = 5;
    p.corners[0].v = 6;
    p.corners[1].u = 7;
    let b = p.prepare(9, false, 12).unwrap();
    assert_eq!((p.corners[1].x, b.top, b.bottom), (6, 2, 2));
}

#[test]
fn the_same_blend_subtracts_points_and_adds_lines() {
    with_target(7, 6, 18, |t| {
        let mut point = command(9, [(1, 2), (0, 0), (0, 0), (0, 0)], [127, 64, 4]);
        point.blend = 2;
        for (mode, size) in [1, 0, 2, 0, 2, 3, 3, 0, 4, 4, 0].into_iter().enumerate() {
            blank(&t, 255);
            primitives::draw(&t, &point, Bounds::default(), mode as u32);
            for y in 0..6 {
                for x in 0..9 {
                    let hit = (1..1 + size).contains(&x) && (2..2 + size).contains(&y);
                    assert_eq!(t.pixel(t.address(x, y)), if hit { 0x3de } else { 0xffff });
                }
            }
            assert_eq!(t.records.u8(t.pixels - 1), 255);
            assert_eq!(t.records.u8(t.pixels + 108), 255);
        }
        blank(&t, 0);
        let p = command(2, [(1, 1), (4, 2), (0, 0), (0, 0)], [255, 0, 0]);
        let at = |x, y| t.pixel(t.address(x, y));
        primitives::draw(
            &t,
            &p,
            Bounds {
                first: 0,
                count: 2,
                top: 1,
                bottom: 2,
            },
            4,
        );
        assert_eq!(
            [at(1, 1), at(2, 1), at(3, 2), at(4, 2)],
            [0xf800, 0xf800, 0xf800, 0]
        );
        let mut p = command(10, [(2, 4), (4, 1), (0, 0), (0, 0)], [0, 64, 0]);
        p.blend = 2;
        primitives::draw(
            &t,
            &p,
            Bounds {
                first: 1,
                count: 2,
                top: 1,
                bottom: 4,
            },
            4,
        );
        assert_eq!(
            [at(4, 1), at(3, 2), at(3, 3), at(2, 4)],
            [0x400, 0xfc00, 0x400, 0]
        );
    });
}

#[test]
fn clipped_boxes_and_single_pixels_in_half_resolution() {
    with_target(7, 6, 18, |mut t| {
        let mut p = command(5, [(-1, 1), (5, 6), (0, 0), (0, 0)], [255, 64, 4]);
        let at = |x, y| t.pixel(t.address(x, y));
        primitives::draw(&t, &p, Bounds::default(), 4);
        assert_eq!(
            [at(0, 0), at(0, 1), at(3, 5), at(4, 5)],
            [0, 0xfc01, 0xfc01, 0]
        );
        p.style |= 8;
        primitives::draw(&t, &p, Bounds::default(), 4);
        assert_eq!(at(3, 5), 0xfc01);
        p.blend = 2;
        primitives::draw(&t, &p, Bounds::default(), 4);
        assert_eq!(at(3, 5), 0xffc2);
        t.wide = false;
        blank(&t, 0);
        let at = |x, y| t.pixel(t.address(x, y));
        let mut p = command(5, [(2, 2), (1, 1), (0, 0), (0, 0)], [255, 0, 0]);
        primitives::draw(&t, &p, Bounds::default(), 0);
        assert_eq!([at(1, 1), at(2, 1), at(1, 2)], [0x7c00, 0, 0]);
        p.style |= 8;
        p.corners[0].rgb = [0, 0, 255];
        primitives::draw(&t, &p, Bounds::default(), 0);
        assert_eq!(at(1, 1), 0x3c0f);
    });
}
