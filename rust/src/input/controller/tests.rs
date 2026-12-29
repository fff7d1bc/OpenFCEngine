use super::{button::*, layout::directions, *};
use crate::input::{Actions, published, scan::Scan};

fn direct(mode: Mode) -> Frame {
    Frame {
        layout: Pad {
            binding: [0, 1, 2, 9, 4, 5, 6, 7, 8, 255, 255, 3],
            deadzone: 25,
            left: 0,
            right: 4,
        },
        direct: true,
        mode,
        axes: [0; 6],
        buttons: 0,
        report: Scan::F8.0 as u8,
    }
}
fn armed() -> State {
    State {
        gate: Gate::Armed,
        ..State::default()
    }
}
fn key(keys: Keys, scan: Scan) -> bool {
    keys.0[(scan.0 / 64) as usize] & (1u64 << (scan.0 % 64)) != 0
}

#[test]
fn the_four_digital_directions_keep_their_published_bits() {
    for expected in 0..16 {
        let mut buttons = 0;
        for (i, b) in [LEFT, RIGHT, UP, DOWN].into_iter().enumerate() {
            if expected & (1 << i) != 0 {
                buttons |= b;
            }
        }
        assert_eq!(directions(buttons), expected << 28);
    }
}

#[test]
fn only_an_armed_direct_device_can_carry_movement_between_maps() {
    use {Gate::*, Mode::*};
    let mut gate = Armed.transfer(true, Setup, Menu, false);
    assert_eq!(gate, Movement);
    gate = gate.transfer(true, Menu, Loading, false);
    assert_eq!(gate, Movement);
    assert_eq!(gate.transfer(true, Loading, Play, true), Movement);
    assert_eq!(Armed.transfer(true, Play, Play, true), Movement);
    assert_eq!(Armed.transfer(true, Panel, Play, true), Wait);
    assert_eq!(Armed.transfer(true, Loading, Play, false), Wait);
    assert_eq!(Armed.transfer(false, Menu, Play, true), Wait);
    assert_eq!(Wait.transfer(true, Menu, Play, true), Wait);
    let mut state = State {
        gate: Movement,
        ..State::default()
    };
    let mut frame = direct(Play);
    frame.buttons = A | START | UP | L3 | R3;
    assert_eq!(
        state.dispatch(frame, false),
        Output::Movement(Actions::FORWARD)
    );
    assert_eq!(state.gate, Movement);
    frame.buttons = UP;
    assert_eq!(
        state.dispatch(frame, false),
        Output::Direct(Keys::default(), Actions::FORWARD)
    );
    assert_eq!(state.gate, Armed);
    frame.buttons = A;
    assert_eq!(
        state.dispatch(frame, false),
        Output::Direct(Keys::default(), published::USE)
    );
}

#[test]
fn confirmation_stays_with_its_original_destination_for_the_whole_press() {
    use Confirm::*;
    for navigate in [true, false] {
        let first = Released.next(true, navigate);
        assert_eq!(first, if navigate { Return } else { Click });
        assert_eq!(first.next(true, navigate), first);
        assert_eq!(first.next(true, !navigate), first);
        assert_eq!(first.next(false, navigate), Released);
        assert_eq!(first.next(false, !navigate), Released);
        assert_eq!(Released.next(false, navigate), Released);
    }
    let mut f = direct(Mode::Menu);
    let mut state = armed();
    f.buttons = A | DOWN;
    let Output::Menu(keys, false) = state.dispatch(f, false) else {
        panic!()
    };
    assert!(key(keys, Scan::RETURN) && key(keys, Scan::DOWN));
    f.buttons = A;
    f.axes[0] = i16::MIN;
    let Output::Menu(keys, false) = state.dispatch(f, false) else {
        panic!()
    };
    assert!(key(keys, Scan::RETURN));
    assert!(!state.navigate);
}

#[test]
fn neutral_and_takeover_have_distinct_thresholds_and_ignore_unused_axes() {
    let mut f = direct(Mode::Play);
    f.axes[2] = i16::MIN;
    let classify = |f: Frame, state| f.activity(state, f.mode, false);
    let a = classify(f, armed());
    assert!(a.idle && !a.deliberate);
    f.axes[0] = 8192;
    let a = classify(f, armed());
    assert!(!a.idle && !a.deliberate);
    f.axes[0] = 16384;
    assert!(classify(f, armed()).deliberate);
    let mut state = armed();
    state.dispatch(f, false);
    f.axes[0] = 6145;
    assert!(!classify(f, state).idle);
    assert!(classify(f, State::default()).idle);
    f.axes[0] = 6144;
    assert!(classify(f, state).idle);
    f.mode = Mode::Test;
    f.axes = [0; 6];
    f.buttons = START;
    assert!(!classify(f, armed()).deliberate);
    f.mode = Mode::Remap;
    f.buttons = A | RIGHT;
    assert!(!classify(f, armed()).deliberate);
    f.buttons = RIGHT;
    assert!(classify(f, armed()).deliberate);
}

#[test]
fn remapped_scoreboard_buttons_do_not_also_send_escape() {
    let mut frame = direct(Mode::Results);
    frame.layout.binding[1] = 3;
    frame.layout.binding[11] = u8::MAX;
    frame.buttons = B | BACK;
    let mut state = armed();
    assert_eq!(
        state.dispatch(frame, false),
        Output::Direct(Keys::default(), Actions::MAP)
    );
    frame.buttons |= START;
    let Output::Direct(keys, Actions::MAP) = state.dispatch(frame, false) else {
        panic!()
    };
    assert!(key(keys, Scan::ESCAPE));
    frame.direct = false;
    frame.buttons = Y | BACK;
    let Output::Keyboard(keys) = state.dispatch(frame, false) else {
        panic!()
    };
    assert!(key(keys, Scan::TAB) && key(keys, Scan::E));
}

#[test]
fn independent_stick_roles_cancel_only_opposed_game_actions() {
    let mut frame = direct(Mode::Play);
    frame.layout.right = 3;
    frame.axes = [32767, -32768, -32768, 32767, 0, 0];
    let mut state = armed();
    let Output::Direct(_, word) = state.dispatch(frame, false) else {
        panic!()
    };
    assert_eq!(word, Actions::TURN_RIGHT | Actions::FORWARD | Actions::LEFT);
    frame.buttons = DOWN | LEFT | RB;
    let Output::Direct(_, word) = state.dispatch(frame, false) else {
        panic!()
    };
    assert_eq!(word, 0);
    frame.axes = [0; 6];
    frame.buttons = LB | RB;
    let Output::Direct(_, word) = state.dispatch(frame, false) else {
        panic!()
    };
    assert_eq!(word, Actions::LEFT | Actions::RIGHT);
}
#[test]
fn the_watch_cancels_stale_actions_before_the_next_pump() {
    use routing::{Change::*, Watch};
    let mut watch = Watch {
        window: 13,
        instance: 20,
        focused: true,
        ..Watch::default()
    };
    watch.observe(Added);
    watch.observe(Axis(20, 2, i16::MIN));
    watch.observe(Button(20, 1, true));
    watch.observe(Axis(99, 2, 500));
    watch.observe(Button(20, 26, true));
    watch.observe(Focus(12, false));
    watch.observe(Remove(99));
    watch.observe(Remap(99));
    assert!(watch.publish() && watch.pending.rescan && watch.pending.other_reset);
    assert!(watch.pending.other_input && !watch.pending.refresh);
    assert_eq!(watch.sample.axes[2], i16::MIN);
    assert_eq!(watch.sample.buttons, B);
    watch.observe(Focus(13, false));
    watch.observe(Focus(13, true));
    assert!(!watch.publish() && watch.pending.refresh && watch.focused);
    let _ = core::mem::take(&mut watch.pending);
    assert!(watch.publish());
    watch.observe(Moved(13, 11., 15.));
    watch.observe(Moved(14, 100., 200.));
    watch.observe(Remap(20));
    assert_eq!(watch.pending.mouse, Some((11., 15.)));
    assert!(!watch.publish() && watch.pending.refresh);
    watch.observe(Remove(20));
    assert!(!watch.publish() && watch.pending.removed);
    watch.clear();
    assert_eq!(watch.sample.buttons, 0);
    assert_eq!(watch.sample.axes, [0; 6]);
}

#[test]
fn shared_edges_use_dispatch_order_and_tolerate_a_cleared_keyboard() {
    use routing::Sources;
    for pad_first in [false, true] {
        let mut key = Sources::EMPTY;
        assert!(!key.consume(pad_first, true, false, false));
        assert!(!key.consume(!pad_first, true, true, false));
        assert!(key.consume(pad_first, false, true, false));
        assert!(!key.consume(!pad_first, false, true, false));
        assert!(!key.consume(true, true, false, true));
        assert!(key.consume(false, true, true, true));
        assert!(!key.consume(false, false, false, true));
    }
}

#[test]
fn pad_click_keeps_the_hovered_map_row_until_the_stick_moves() {
    use crate::render::{
        output::{ORIGINAL, Pixels},
        screen::{Layout, Scale},
    };
    let window = Pixels { w: 1280, h: 720 };
    let output = Pixels { w: 2560, h: 1440 };
    let layout = Layout::fit(ORIGINAL, output, Scale::Sharp);
    let menu = |(x, y)| layout.pointer(window, output, x, y, false);
    let mut watch = routing::Watch {
        window: 7,
        ..Default::default()
    };
    // The second catalogue row starts at y=123. At this density,
    // losing half a window point would click the row above it.
    watch.observe(routing::Change::Moved(7, 778.25, 184.5));
    let mut pointer = routing::Pointer::from_mouse(watch.pending.mouse.unwrap());
    assert_eq!(pointer.click(), (778.25, 184.5));
    assert_eq!(menu(pointer.click()), (412, 123));
    assert_eq!(menu((778., 184.)), (412, 122));

    // Until the first whole-point motion the displayed pointer stays put.
    let size = (window.w, window.h);
    assert_eq!(pointer.advance(size, [1, 0], 2), None);
    assert_eq!(pointer.click(), (778.25, 184.5));
    assert_eq!(pointer.advance(size, [1, 0], 1), Some((778, 184)));
    assert_eq!(pointer.click(), (779., 184.));
}

#[test]
fn pointer_keeps_fractional_steps_and_clamps_to_the_window() {
    let mut pointer = routing::Pointer::centered(0, 0);
    for _ in 0..3 {
        assert_eq!(pointer.advance((640, 480), [1, 0], 1), None);
    }
    assert_eq!(pointer.advance((640, 480), [1, 0], 1), Some((0, 0)));
    for _ in 0..100 {
        pointer.advance((640, 480), [1, 1], 50);
    }
    assert_eq!(pointer.position(), (639, 479));
    assert_eq!(pointer.advance((0, 0), [-1, -1], 1), Some((639, 479)));
    assert_eq!(pointer.position(), (0, 0));
}

#[test]
fn auto_wraps_the_enumeration_while_absent_ids_have_no_neighbours() {
    use routing::Devices;
    let ids = [4, 60, 8];
    let d = Devices::read(&ids, 0, 2);
    assert_eq!((d.previous, d.next, d.count, d.at), (8, 4, 3, 60));
    let d = Devices::read(&ids, 60, 0);
    assert_eq!((d.previous, d.next, d.ordinal), (4, 8, 2));
    let d = Devices::read(&ids, 7, 5);
    assert_eq!((d.previous, d.next, d.ordinal, d.at), (0, 0, 0, 0));
}

#[test]
fn meter_names_and_held_thresholds_do_not_leak_between_devices() {
    use monitor::{Info, Meter, display_name};
    use routing::Sample;
    let mut info = Info::disconnected(2);
    assert_eq!(info.input(), c"DISCONNECTED");
    assert_eq!((info.connected, info.ordinal, info.count), (false, 0, 2));
    info.instance = 22;
    info.name = display_name(b" \nTWIN <pad>\t 5/");
    assert_eq!(info.name(), c"TWIN PAD 5/");
    assert_eq!(&display_name(b"\xff")[..8], b"GAMEPAD\0");
    let mut m = Meter::default();
    let mut s = Sample {
        axes: [8192, 0, 16384, 0, 8192, 0],
        buttons: LEFT | A,
    };
    info.sample(s, 25, 4, &mut m);
    assert_eq!(
        (info.horizontal, info.stick_active, info.right_stick_active),
        (0, 1, 1)
    );
    assert_eq!(
        info.input(),
        c"A  D-PAD LEFT  STICK RIGHT  RIGHT STICK RIGHT  LT"
    );
    assert_eq!(info.held, 1 | 1 << 6 | 1 << 9);
    s.axes = [6145, 0, -12289, 0, 6145, 0];
    info.sample(s, 25, 4, &mut m);
    assert_eq!(info.held, 1 | 1 << 6 | 1 << 9);
    info.instance = 25;
    info.sample(s, 25, 4, &mut m);
    assert_eq!(info.held, 1);
    assert_eq!(info.stick_active, 0);
    s.axes = [i16::MIN, 0, 0, 0, i16::MAX, 0];
    info.sample(s, 25, 4, &mut m);
    assert_eq!((info.percent[0], info.percent[4]), (-100, 100));
}

#[test]
fn remap_uses_only_fresh_controls_from_its_selected_device() {
    use monitor::{Capture, Info};
    use routing::Change::*;
    let mut info = Info::disconnected(2);
    info.instance = 17;
    info.held = 1 | 1 << 6;
    info.start_held = true;
    let mut c = Capture::begin(&info);
    let mut transition = |e| c.read(Some(e));
    assert_eq!(transition(Button(18, 1, true)), -2);
    assert_eq!(transition(Button(17, 0, true)), -2);
    assert_eq!(transition(Button(17, 0, false)), -2);
    assert_eq!(transition(Button(17, 0, true)), 0);
    assert_eq!(transition(Axis(17, 4, 6145)), -2);
    assert_eq!(transition(Axis(17, 4, 6144)), -2);
    assert_eq!(transition(Axis(17, 4, 8192)), 6);
    assert_eq!(transition(Axis(17, 2, 32767)), -2);
    assert_eq!(transition(Button(17, 6, true)), -2);
    assert_eq!(transition(Button(17, 6, false)), -2);
    assert_eq!(transition(Button(17, 6, true)), -1);
    assert_eq!(transition(Remap(18)), -2);
    assert_eq!(transition(Remap(17)), -1);
    assert_eq!(transition(Focus(3, false)), -1);
    assert_eq!(transition(Remove(17)), -1);
}
#[test]
fn the_unassigned_click_chord_obeys_the_gameplay_report_key() {
    let mut frame = direct(Mode::Play);
    frame.buttons = L3 | R3;
    frame.layout.binding[11] = u8::MAX;
    for report in [Scan::F8, Scan::F9] {
        frame.report = report.0 as u8;
        let Output::Direct(keys, actions) = armed().dispatch(frame, false) else {
            panic!("direct controller expected")
        };
        assert_eq!(actions, 0);
        assert_eq!(key(keys, Scan::F8), report == Scan::F8);
        assert_eq!(key(keys, Scan::F9), report == Scan::F9);
    }
}
