use super::*;
use std::cell::Cell;

struct Host {
    filter: Cell<Filter>,
    offered: Cell<Option<u8>>,
    key: Cell<Option<(u8, bool)>>,
    pointer: Cell<Option<(u32, i32, i32)>>,
    action: Cell<Option<Pointer>>,
    handled: Cell<bool>,
    active: Cell<bool>,
}
impl Host {
    fn new() -> Self {
        Self {
            filter: Cell::new(Filter::Passed),
            offered: Cell::new(None),
            key: Cell::new(None),
            pointer: Cell::new(None),
            action: Cell::new(None),
            handled: Cell::new(false),
            active: Cell::new(true),
        }
    }
}
impl Target for Host {
    fn request_close(&self) -> bool {
        self.active.get()
    }
    fn filter(&self, key: u8) -> Filter {
        self.offered.set(Some(key));
        self.filter.get()
    }
    fn key(&self, key: u8, down: bool) {
        self.key.set(Some((key, down)));
    }
    fn position(&self, action: Pointer) -> (i32, i32, bool) {
        self.action.set(Some(action));
        (19, 42, self.handled.get())
    }
    fn pointer(&self, code: u32, x: i32, y: i32) {
        self.pointer.set(Some((code, x, y)));
    }
}

#[test]
fn shortcuts_respect_the_filter_and_never_repeat() {
    let host = Host::new();
    let send = |scan, mods, down, repeat| {
        route(
            &host,
            Event::Key {
                scan,
                modifiers: Modifiers(mods),
                down,
                repeat,
            },
        )
    };
    host.filter.set(Filter::Consumed);
    assert_eq!(send(Scan::F11, 0, true, false), Command::Done);
    assert_eq!(host.offered.take(), Some(122));
    host.filter.set(Filter::Passed);
    for (scan, mods, effect) in [
        (Scan::F11, 0, Command::Toggle),
        (Scan::F12, 0, Command::NextScale),
        (Scan::RETURN, 0x100, Command::Toggle),
    ] {
        assert_eq!(send(scan, mods, true, false), effect);
        assert_eq!(send(scan, mods, true, true), Command::Done);
        assert_eq!(host.key.get(), None);
    }
    assert_eq!(send(Scan::RETURN, 0x100, false, false), Command::Done);
    assert_eq!(host.key.take(), Some((13, false)));
    host.filter.set(Filter::Absent);
    assert_eq!(send(Scan::RETURN, 0x100, false, false), Command::Done);
    assert_eq!(host.key.get(), None);
    assert_eq!(send(Scan::KEYPAD_ENTER, 0x200, true, false), Command::Done);
    assert_eq!(host.key.take(), Some((13, true)));
    assert_eq!(send(Scan(224), 0x440, true, false), Command::Done);
    assert_eq!(host.key.get(), None);
    send(Scan(224), 0x440, false, false);
    assert_eq!(host.key.take(), Some((17, false)));
    send(Scan(u32::MAX), 0, true, false);
    assert_eq!(host.offered.get(), Some(0));
    assert_eq!(host.key.get(), None);
}

#[test]
fn only_left_clicks_offer_the_filter_and_motion_is_always_published() {
    let host = Host::new();
    host.filter.set(Filter::Consumed);
    route(
        &host,
        Event::Button {
            button: 1,
            down: true,
        },
    );
    assert_eq!(host.offered.take(), Some(0));
    assert_eq!(host.action.get(), None);
    for (button, down, code) in [(2, true, 0x207), (3, false, 0x205), (8, true, 0x201)] {
        route(&host, Event::Button { button, down });
        assert_eq!(host.offered.get(), None);
        assert_eq!(host.action.take(), Some(Pointer::Other));
        assert_eq!(host.pointer.take(), Some((code, 19, 42)));
    }
    host.handled.set(true);
    host.filter.set(Filter::Passed);
    route(
        &host,
        Event::Button {
            button: 1,
            down: false,
        },
    );
    assert_eq!(host.action.take(), Some(Pointer::Release));
    assert_eq!(host.pointer.get(), None);
    route(&host, Event::Motion);
    assert_eq!(host.action.take(), Some(Pointer::Move));
    assert_eq!(host.pointer.take(), Some((0x200, 19, 42)));
}

#[test]
fn close_before_startup_and_flipped_wheel_extremes() {
    let host = Host::new();
    assert_eq!(route(&host, Event::Quit), Command::Done);
    host.active.set(false);
    assert_eq!(route(&host, Event::Quit), Command::Exit);
    assert_eq!(
        route(&host, Event::Window { redraw: true }),
        Command::Invalidate
    );
    host.filter.set(Filter::Consumed);
    assert_eq!(route(&host, Event::Window { redraw: true }), Command::Done);
    for steps in [i32::MIN, -1, 0, 1, i32::MAX] {
        let expected = if steps == 0 {
            Command::Done
        } else {
            Command::Wheel(steps.wrapping_neg())
        };
        assert_eq!(
            route(
                &host,
                Event::Wheel {
                    steps,
                    flipped: true
                }
            ),
            expected
        );
    }
}
