use super::super::{
    MULTIPLY,
    module_tests::{blank, with_target},
};
use super::*;
use Raster::*;

fn clear(t: &Target<'_>, value: u32) {
    blank(t, 0xa5);
    for y in 0..t.height {
        for x in 0..t.width {
            t.put(t.address(x, y), value);
        }
    }
}

fn check(t: &Target<'_>, expected: impl Fn(i32, i32) -> u32) {
    for k in 0..8 {
        assert_eq!(t.records.u8(t.pixels - 1 - k), 0xa5);
        assert_eq!(t.records.u8(t.pixels + t.pitch * t.height as u32 + k), 0xa5);
    }
    for y in 0..t.height {
        for x in 0..t.width {
            assert_eq!(t.pixel(t.address(x, y)), expected(x, y));
        }
        for k in 2 * t.width as u32..t.pitch {
            assert_eq!(t.records.u8(t.address(0, y) + k), 0xa5);
        }
    }
}

#[test]
fn the_two_halves_of_a_quad_use_the_same_light_bank() {
    with_target(6, 4, 16, |t| {
        let vertices = [(0, 0), (0, 4), (6, 4), (6, 0)].map(|(x, y)| Vertex {
            x,
            y,
            level: 4,
            rgb: [8, 12, 16],
            ..Default::default()
        });
        let modes = [
            Add,
            Subtract,
            Texture,
            Marker,
            TextureAdd,
            TextureSubtract,
            TintAdd,
            TintSubtract,
            Bank,
            BankMarker,
            BankAdd,
            BankSubtract,
            Lit,
            LitAdd,
            White,
        ];
        let colours = [
            0x634e, 0x41c6, 0x39e9, 0x4229, 0x8c53, 0x18c1, 0x5b0e, 0x4a06, 0x6a53, 0x6a53, 0xbcdd,
            0x0040, 0x0001, 0x528b, 0xffff,
        ];
        let base = 0x528a;
        for i in 0..4096 {
            t.records
                .set_u8(MULTIPLY + i, (((i / 32) * (i % 32)) >> 5) as u8);
        }
        t.put(t.palette + 2, 0x39e9);
        t.put(t.palette + 2 * 257, 0x6a53);
        for texel in [0, 1] {
            t.records.set_u8(t.texture, texel);
            for (mode, colour) in modes.into_iter().zip(colours) {
                clear(&t, base);
                draw(&t, mode, &vertices);
                let skipped = texel == 0 && !matches!(mode, Add | Subtract | White);
                check(&t, |_, _| if skipped { base } else { colour });
            }
        }
    });
}

#[test]
fn a_clipped_texture_samples_one_pixel_beyond_the_left_edge() {
    with_target(6, 4, 16, |t| {
        clear(&t, 0);
        let vertices =
            [(-2, -1, 0.0), (-2, 3, 0.0), (6, -1, 8.0 * 65536.0)].map(|(x, y, u)| Vertex {
                x,
                y,
                u,
                ..Default::default()
            });
        for i in 0..16 {
            t.records.set_u8(t.texture + i, i as u8);
            t.put(t.palette + 2 * i, 0x100 + i);
        }
        draw(&t, Texture, &vertices);
        check(&t, |x, y| if x < 4 - 2 * y { 0x103 + x as u32 } else { 0 });
    });
}

#[test]
fn x87_integer_ties_overflow_and_invalid_inputs() {
    for n in -4i32..=4 {
        let tie = f64::from(n) + 0.5;
        let even = (n + (n & 1)) as u32;
        assert_eq!(nearest(tie.next_down()), n as u32);
        assert_eq!(nearest(tie), even);
        assert_eq!(nearest(tie.next_up()), (n + 1) as u32);
        for x in [tie.next_down(), tie, tie.next_up()] {
            assert_eq!(truncate(x), (if n < 0 { n + 1 } else { n }) as u32);
        }
    }
    for x in [0.0, -0.0, f64::MIN_POSITIVE, -f64::MIN_POSITIVE] {
        assert_eq!((nearest(x), truncate(x)), (0, 0));
    }
    for x in [
        -2147483648.0,
        -2147483648.5,
        2147483648.0,
        f64::INFINITY,
        f64::NEG_INFINITY,
        f64::NAN,
    ] {
        assert_eq!((nearest(x), truncate(x)), (0x80000000, 0x80000000));
    }
    assert_eq!(nearest(2147483647.0), 0x7fffffff);
    assert_eq!(
        (nearest(2147483647.5), truncate(2147483647.5)),
        (0x80000000, 0x7fffffff)
    );
    assert_eq!(
        (nearest(-2147483647.5), truncate(-2147483647.5)),
        (0x80000000, 0x80000001)
    );
}
