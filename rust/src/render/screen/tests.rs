use super::*;

#[test]
fn filters_wrap_and_reject_unknown_names() {
    let mut mode = Scale::Sharp;
    for name in [c"sharp", c"smooth", c"crt", c"nearest", c"integer"] {
        assert_eq!(mode.name(), name);
        assert_eq!(Scale::named(name), Some(mode));
        mode = mode.next();
    }
    assert_eq!(mode, Scale::Sharp);
    assert_eq!(Scale::named(c"wide"), None);
}

#[test]
fn fractional_upscale_uses_a_whole_prescale_and_scanlines() {
    let output = Pixels { w: 1920, h: 1080 };
    for mode in [Scale::Sharp, Scale::Crt] {
        let l = Layout::fit(ORIGINAL, output, mode);
        assert_eq!(l.prescale, 2);
        assert_eq!(
            l.destination,
            Area {
                x: 240,
                y: 0,
                size: Pixels { w: 1440, h: 1080 }
            }
        );
        for row in 0..480 {
            let stripe = l.stripe(row);
            assert_eq!(stripe.x, 240);
            assert_eq!(stripe.size.w, 1440);
            assert_eq!(stripe.y, (3 * row + 2) * 1080 / 1440);
            assert_eq!(stripe.size.h, ((row + 1) * 1080 / 480 - stripe.y).max(1));
        }
    }
    let integer = Layout::fit(ORIGINAL, output, Scale::Integer);
    assert_eq!(
        integer.destination,
        Area {
            x: 320,
            y: 60,
            size: Pixels { w: 1280, h: 960 }
        }
    );
    assert_eq!(integer.prescale, 0);
    let small = Layout::fit(ORIGINAL, Pixels { w: 480, h: 272 }, Scale::Integer);
    assert_eq!(small.destination.size, Pixels { w: 362, h: 272 });
    assert_eq!(small.prescale, 0);
    let low = Layout::fit(
        Pixels { w: 512, h: 384 },
        Pixels { w: 1366, h: 768 },
        Scale::Sharp,
    );
    assert_eq!(
        low.destination,
        Area {
            x: 171,
            y: 0,
            size: Pixels { w: 1024, h: 768 }
        }
    );
    assert_eq!(low.prescale, 0);
}

#[test]
fn menu_resize_takes_effect_before_present_while_gameplay_uses_shown_edges() {
    let window = Pixels { w: 1280, h: 720 };
    let output = Pixels { w: 2560, h: 1440 };
    let old = Layout::fit(ORIGINAL, ORIGINAL, Scale::Nearest);
    let menu = |x, y| old.pointer(window, output, x, y, false);
    for j in 0..480 {
        assert_eq!(menu(640., 1.5 * j as f32), (320, j))
    }
    for i in 0..640 {
        assert_eq!(menu(160. + 1.5 * i as f32, 360.), (i, 240))
    }
    assert_eq!(menu(8., -10.), (0, 0));
    assert_eq!(menu(1279., 720.), (639, 479));
    let game = Layout::fit(ORIGINAL, output, Scale::Integer);
    assert_eq!(game.pointer(window, output, 1119., 719., true), (639, 479));
    assert_eq!(game.pointer(window, output, 160., 0., true), (0, 0));
}
