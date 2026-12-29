use super::*;
use crate::{input::desktop::Desktop, records::fixture};
use std::cell::{Cell, RefCell};

struct Host<'a> {
    r: Records<'a>,
    now: Cell<u64>,
    log: RefCell<String>,
    desktop: RefCell<Desktop>,
    arm: bool,
    dismiss: bool,
}
impl<'a> Host<'a> {
    fn new(r: Records<'a>) -> Self {
        let mut desktop = Desktop::new();
        desktop.begin(640, 480);
        Self {
            r,
            desktop: RefCell::new(desktop),
            now: Cell::new(u64::MAX - 2),
            log: RefCell::default(),
            arm: true,
            dismiss: false,
        }
    }
    fn note(&self, c: char) {
        self.log.borrow_mut().push(c);
    }
}
impl Events for Host<'_> {
    fn session(&self) {
        self.note('s');
    }
    fn next(&self) -> Option<Event> {
        self.desktop.borrow_mut().next()
    }
    fn pump(&self) {
        self.note('p');
    }
    fn close(&self) {
        assert_eq!(self.r.u8(FOCUS), 1);
        self.note('c');
    }
    fn motion(&self, _: i32, _: i32) {
        self.r.set_u8(MENU_ACTIVE, 0);
        self.note('m');
    }
    fn button(&self, _: u32, _: bool) {
        self.note('b');
        // A modal click delivers a new pointer message and a redraw.
        let mut desktop = self.desktop.borrow_mut();
        desktop.pointer(0x200, 8, 7);
        desktop.pointer(0x202, 8, 7);
        desktop.invalidate();
    }
    fn redraw(&self) {
        self.note('r');
    }
    fn exit(&self) {
        assert_eq!(self.r.u8(FOCUS), 0);
        self.note('x');
    }
}
impl Splash for Host<'_> {
    fn draw(&self) {
        assert_eq!(self.r.u32(DISPLAY), 0);
        assert_eq!(self.r.u8(MENU_ACTIVE), 0);
        self.note('d');
    }
    fn ticks(&self) -> u64 {
        self.note('t');
        let now = self.now.get();
        self.now.set(now.wrapping_add(1));
        now
    }
    fn begin(&self) -> bool {
        self.note('a');
        self.arm
    }
    fn pressed(&self) -> bool {
        self.note('k');
        self.dismiss
    }
    fn wait(&self) {
        self.note('w');
    }
    fn end(&self) {
        self.note('e');
    }
}

#[test]
fn callbacks_can_add_input_and_change_menu_ownership_without_nested_borrows() {
    fixture(0x480000, 0x50000, |r| {
        let host = Host::new(r);
        r.set_u8(MENU_ACTIVE, 1);
        host.desktop.borrow_mut().pointer(0x201, 4, 5);
        assert!(!poll(r, &host));
        assert_eq!(host.log.take(), "sbmrp");
        r.set_u8(FOCUS, 1);
        host.desktop.borrow_mut().close();
        process(r, &host);
        assert_eq!(host.log.take(), "scx");
    });
}

#[test]
fn splash_drains_launch_input_and_checks_the_clock_before_each_wait() {
    fixture(0x480000, 0x50000, |r| {
        for (arm, dismiss, duration, expected) in [
            (true, true, 10, "dtspatspke"),
            (false, true, 0, "dtspat"),
            (true, false, 4, "dtspatspktwtspktte"),
            (false, true, 4, "dtspatsptwtsptt"),
        ] {
            let mut host = Host::new(r);
            host.arm = arm;
            host.dismiss = dismiss;
            r.set_u8(MENU_ACTIVE, 9);
            opening(r, &host, duration);
            assert_eq!(host.log.take(), expected);
            assert_eq!(r.u8(MENU_ACTIVE), 9);
            assert_eq!(r.u32(DISPLAY), u32::MAX);
        }
    });
}
