use super::*;

fn key(scan: Scan, down: bool) -> Key {
    Key {
        scan,
        down,
        repeat: false,
        modifiers: Modifiers(0),
        from_pad: false,
    }
}
fn transition(d: &mut Desktop, scan: Scan, down: bool) {
    d.bind(key(scan, down), true);
    d.set_held(scan.binding(), down);
    d.before_sample(true);
}

#[test]
fn shift_and_control_preserve_both_sides_in_either_release_order() {
    for (first, second, a, b) in [
        (Scan::LEFT_SHIFT, Scan::RIGHT_SHIFT, 0xa0, 0xa1),
        (Scan::RIGHT_SHIFT, Scan::LEFT_SHIFT, 0xa1, 0xa0),
        (Scan::LEFT_CTRL, Scan::RIGHT_CTRL, 0xa2, 0xa3),
        (Scan::RIGHT_CTRL, Scan::LEFT_CTRL, 0xa3, 0xa2),
    ] {
        let mut d = Desktop::new();
        let generic = first.binding();
        transition(&mut d, first, true);
        assert!(d.held(a) && !d.held(b) && d.held(generic));
        transition(&mut d, second, true);
        assert!(d.held(a) && d.held(b) && d.held(generic));
        transition(&mut d, first, false);
        assert!(!d.held(a) && d.held(b) && d.held(generic));
        d.before_sample(true);
        assert!(!d.held(a) && d.held(b) && d.held(generic));
        transition(&mut d, second, false);
        assert!(!d.held(a) && !d.held(b) && !d.held(generic));

        for id in [generic, a, b] {
            d.key(id, true);
            d.key(id, false);
        }
        transition(&mut d, second, true);
        assert_eq!(d.lose_focus(), (2, 0));
        d.before_sample(true);
        assert_eq!([d.bits(a), d.bits(b), d.bits(generic)], [1; 3]);
        d.set_held(generic, true);
        d.before_sample(true);
        assert_eq!(d.bits(generic), 129);
    }
}

#[test]
fn gui_reserves_control_down_but_never_its_release() {
    let mut d = Desktop::new();
    d.bind(
        Key {
            modifiers: Modifiers(0x400),
            ..key(Scan::LEFT_CTRL, true)
        },
        true,
    );
    assert!(!d.held(0xa2));
    d.bind(key(Scan::RIGHT_CTRL, true), true);
    assert!(d.held(0xa3));
    d.bind(
        Key {
            modifiers: Modifiers(0x800),
            ..key(Scan::RIGHT_CTRL, false)
        },
        true,
    );
    assert!(!d.held(0xa3));
    for (scan, id) in [
        (Scan::APPLICATION, 0x5d),
        (Scan::MENU, 0x5d),
        (Scan::HELP, 0x2f),
    ] {
        d.bind(key(scan, true), true);
        assert_eq!(d.bits(id), 128);
        d.bind(key(scan, false), true);
        assert_eq!(d.bits(id), 0);
    }
    for scan in [Scan(82), Scan(226), Scan::ESCAPE] {
        d.bind(key(scan, true), true);
    }
    assert!((0..=255).all(|id| d.bits(id) == 0));
}

#[test]
fn escape_tap_spans_extra_map_samples_but_never_leaks_into_the_next_world_step() {
    let mut d = Desktop::new();
    let tap = |d: &mut Desktop, live: bool| {
        d.bind(key(Scan::ESCAPE, true), live);
        d.bind(key(Scan::ESCAPE, false), live);
    };
    tap(&mut d, false);
    assert!(!d.before_sample(true));
    tap(&mut d, true);
    assert!(!d.before_sample(false));
    assert!(!d.before_sample(true));
    tap(&mut d, true);
    assert!(d.before_sample(true));
    assert!(!d.before_sample(true));
    assert!(d.held(0x1b));
    d.after_sample();
    assert!(!d.held(0x1b));
    tap(&mut d, true);
    d.lose_focus();
    assert!(!d.before_sample(true));
    d.set_held(0x1b, true);
    tap(&mut d, true);
    assert!(!d.before_sample(true));
    d.after_sample();
    assert!(d.held(0x1b));
}

#[test]
fn setup_arrows_survive_start_and_pad_return_does_not_inherit_alt() {
    let mut d = Desktop::new();
    d.setup_arrow(key(Scan(79), true));
    d.setup_arrow(key(Scan::SPACE, true));
    assert!(d.held(0x27) && !d.held(32));
    d.setup_arrow(key(Scan(79), false));
    assert!(!d.held(0x27));
    d.set_held(0x12, true);
    assert_eq!(d.reserve(key(Scan::TAB, true)), Shortcut::ReservedTab);
    assert_eq!(d.reserve(key(Scan::TAB, false)), Shortcut::Consume);
    let enter = key(Scan::RETURN, true);
    let alt = Key {
        modifiers: Modifiers(0x100),
        ..enter
    };
    assert_eq!(d.reserve(alt), Shortcut::PassToScreen);
    assert_eq!(
        d.reserve(Key {
            from_pad: true,
            ..enter
        }),
        Shortcut::Continue
    );
    assert_eq!(
        d.reserve(Key {
            repeat: true,
            ..enter
        }),
        Shortcut::Consume
    );
    assert_eq!(d.reserve(key(Scan::RETURN, false)), Shortcut::Consume);
    assert_eq!(d.reserve(enter), Shortcut::Continue);
    assert_eq!(
        d.reserve(Key {
            repeat: true,
            ..alt
        }),
        Shortcut::Consume
    );
    assert_eq!(d.reserve(key(Scan::RETURN, false)), Shortcut::Continue);
}
