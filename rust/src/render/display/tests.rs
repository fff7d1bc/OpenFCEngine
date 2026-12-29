use super::*;
use crate::records::fixture;
use core::cell::{Cell, RefCell};

const FIRST: u32 = 0x520000;
const SECOND: u32 = 0x620000;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Event {
    Allocate(u32),
    Release(u32),
    Bind(u32),
    Present,
    Publish(u32, bool, u32, u32),
    Unlock(u32, u32),
    Poll,
}
use Event::*;

struct Screen<'a> {
    r: Records<'a>,
    current: Cell<Display>,
    events: RefCell<Vec<Event>>,
    allocations: Cell<u32>,
    fail: Cell<u32>,
    resume_menu: Cell<bool>,
    suspend_on_unlock: Cell<bool>,
    close_on_poll: Cell<bool>,
}
impl Storage for Screen<'_> {
    fn allocate(&self, bytes: u32) -> u32 {
        assert!(bytes <= 0x100000);
        self.events.borrow_mut().push(Allocate(bytes));
        let n = self.allocations.get() + 1;
        self.allocations.set(n);
        if self.fail.get() == n {
            0
        } else if n % 2 == 1 {
            FIRST
        } else {
            SECOND
        }
    }
    fn release(&self, key: u32) {
        self.events.borrow_mut().push(Release(key));
    }
}
impl Host for Screen<'_> {
    fn state(&self) -> Display {
        self.current.get()
    }
    fn store(&self, state: Display) {
        self.current.set(state);
    }
    fn bind(&self, _: Records<'_>, front: Option<Surface>) {
        self.events
            .borrow_mut()
            .push(Bind(front.map_or(0, |s| s.base)));
    }
    fn publish(&self, r: Records<'_>, front: Surface, flip: bool) {
        assert_eq!(self.state().pair.unwrap().front, front);
        self.events.borrow_mut().push(Publish(
            front.base,
            flip,
            r.u32(FRONT_BITS),
            r.u32(BACK_BITS),
        ));
    }
    fn desktop(&self) -> (i32, i32) {
        (1920, 1080)
    }
    fn present(&self) {
        self.events.borrow_mut().push(Present);
        if self.resume_menu.get() {
            self.r.set_u8(SYSTEM, 1);
            self.r.set_u8(FOCUS, 1);
        }
    }
    fn unlock(&self) {
        self.events
            .borrow_mut()
            .push(Unlock(self.r.u32(FRONT_BITS), self.r.u32(BACK_BITS)));
        if self.suspend_on_unlock.get() {
            self.r.set_u8(SUSPENDED, 1);
        }
    }
    fn invalidate(&self, r: Records<'_>) {
        self.events.borrow_mut().push(Poll);
        assert!(visible(r) || r.u8(SUSPENDED) != 0);
        if self.close_on_poll.get() {
            close(r, self);
        }
    }
}

fn run(test: impl FnOnce(Records<'_>, &Screen<'_>)) {
    fixture(0x480000, 0x300000, |r| {
        let host = Screen {
            r,
            current: Cell::new(Display::new()),
            events: RefCell::default(),
            allocations: Cell::new(0),
            fail: Cell::new(0),
            resume_menu: Cell::new(false),
            suspend_on_unlock: Cell::new(false),
            close_on_poll: Cell::new(false),
        };
        r.set_u32(REQUEST, 4);
        for (i, w, h) in [(4, 640, 480), (5, 800, 600)] {
            let at = MODES + i * MODE_BYTES;
            r.set_u32(at, w);
            r.set_u32(at + 4, h);
        }
        test(r, &host);
    });
}

#[test]
fn logical_resolution_and_wrapping_last_pixel() {
    for size in [(1920, 1080), (640, 480), (0, 0), (4096, 2160)] {
        assert!(has_800(size));
    }
    for size in [(1280, 854), (1728, 1117)] {
        assert!(!has_800(size));
    }
    let values = [
        i32::MIN,
        i32::MIN + 1,
        -0x40000000,
        -640,
        -10,
        -1,
        0,
        1,
        2,
        3,
        480,
        640,
        1080,
        3840,
        0x3fffffff,
        0x40000000,
        i32::MAX,
    ];
    for a in values {
        for b in values {
            assert_eq!(
                last(a as u32, b as u32),
                (i64::from(a) + i64::from(b) - 1) as u32
            );
        }
    }
    run(|r, h| {
        for available in [false, true] {
            h.store(Display {
                has_800: available,
                ..h.state()
            });
            for i in 0..11 {
                r.set_u32(REQUEST, i);
                pick_resolution(r, h);
                assert_eq!(r.u32(REQUEST), if i > 4 && available { 5 } else { 4 });
            }
        }
        assert_eq!(start(r, h), 0);
        assert_eq!(start(r, h), 0);
        assert_eq!(h.allocations.get(), 2);
    });
}

#[test]
fn window_failure_policy_and_partial_open_cleanup() {
    for (mode, full, accepted) in [(4, 0, true), (5, 0, false), (4, 1, false)] {
        for fail in [1, 2] {
            run(|r, h| {
                h.fail.set(fail);
                r.set_u32(REQUEST, mode);
                assert_eq!(select(r, h, full), accepted);
                assert_eq!(status(r), ERROR);
                assert_eq!(r.u32(BACK_PITCH), 0);
                assert!(h.state().pair.is_none());
                let bytes = 640 * 480 * 2 + 65536;
                if fail == 2 {
                    assert_eq!(
                        h.events.take(),
                        [Allocate(bytes), Allocate(bytes), Bind(0), Release(FIRST)]
                    );
                } else {
                    assert_eq!(h.events.take(), [Allocate(bytes)]);
                }
            });
        }
    }
    run(|r, h| {
        h.close_on_poll.set(true);
        assert!(setup(r, h, 8, 4, 1, 0));
        assert_eq!(r.u8(ACTIVE), 0);
        assert!(h.state().pair.is_none());
        assert_eq!(
            h.events.take(),
            [
                Allocate(65536 + 64),
                Allocate(65536 + 64),
                Bind(FIRST),
                Poll,
                Bind(0),
                Release(SECOND),
                Release(FIRST)
            ]
        );
    });
}

#[test]
fn suspended_setup_keeps_the_client_and_windowed_copy_clips_it() {
    run(|r, h| {
        r.set_u8(SUSPENDED, 1);
        r.set_u32(REGION, 31);
        assert!(setup(r, h, 800, 600, 0, 1));
        assert_eq!(r.u32(REGION), 31);
        assert_eq!((r.u32(CLIENT + 8), r.u32(CLIENT + 12)), (800, 600));
        r.set_u8(SUSPENDED, 0);
        update_client(r);
        assert_eq!((r.u32(REGION + 8), r.u32(REGION + 12)), (640, 480));
        assert_eq!((r.u32(CLIENT + 8), r.u32(CLIENT + 12)), (640, 480));
        r.set_u8(FULL, 1);
        r.set_u32(LEFT, 20);
        r.set_u32(TOP, 30);
        update_client(r);
        assert_eq!((r.u32(REGION + 8), r.u32(REGION + 12)), (659, 509));
        r.set_u8(MENU_ACTIVE, 1);
        update_client(r);
        assert_eq!((r.u32(REGION + 8), r.u32(REGION + 12)), (800, 600));
        fill(r, h, 0x1234);
        assert_eq!(r.u16(FIRST), 0x1234);
        bars(r, h);
        assert_eq!(r.u16(FIRST), 0);
        assert!(setup(r, h, 0, 0, 0, 1));
        assert_eq!((r.u32(WIDTH), r.u32(HEIGHT)), (800, 600));
    });
}

#[test]
fn flip_and_copy_publish_different_surfaces_and_clear_the_new_back() {
    run(|r, h| {
        assert_eq!(present(r, h, true, 0), ERROR);
        assert!(setup(r, h, 8, 4, 1, 0));
        h.events.take();
        r.set_u8(SUSPENDED, 1);
        assert_eq!(present(r, h, true, 0), 0);
        assert!(h.events.take().is_empty());
        r.set_u8(SUSPENDED, 0);
        clear_back(r, h, 0x1234);
        assert_eq!(present(r, h, true, 0x5678), 0);
        assert_eq!(h.events.take(), [Present, Publish(SECOND, true, 0, 0)]);
        assert_eq!((r.u16(SECOND), r.u16(FIRST)), (0x1234, 0x5678));
        h.resume_menu.set(true);
        h.suspend_on_unlock.set(true);
        r.set_u32(REGION + 8, 8);
        r.set_u32(REGION + 12, 4);
        assert_eq!(present(r, h, true, 0), 0);
        assert_eq!(
            h.events.take(),
            [
                Present,
                Publish(SECOND, false, SECOND, FIRST),
                Unlock(0, FIRST)
            ]
        );
        assert_eq!(r.u32(BACK_BITS), FIRST);
        assert_eq!((r.u16(SECOND), r.u16(FIRST)), (0x5678, 0x5678));
        assert_eq!(r.u32(FRONT_BITS), 0);
        r.set_u8(SUSPENDED, 0);
        h.suspend_on_unlock.set(false);
        unlock(r, h);
        assert_eq!((r.u32(BACK_BITS), r.u32(BACK_PITCH)), (0, 0));
    });
}

#[test]
fn menu_blits_use_client_origin_and_backend_flags_are_independent() {
    run(|r, h| {
        assert!(setup(r, h, 8, 4, 1, 0));
        let source = h.state().pair.unwrap().back;
        source.fill(r, 0xabc1);
        r.set_u32(CLIENT, 2);
        r.set_u32(CLIENT + 4, 1);
        assert!(blit(r, h, source, -1, 0, 3));
        assert_eq!(r.u16(FIRST + 16), 0);
        assert_eq!(r.u16(FIRST + 18), 0xabc1);
        assert_eq!(r.u16(FIRST + 22), 0xabc1);
        assert_eq!(r.u16(FIRST + 24), 0);
        for bits in 0..8 {
            r.set_u32(RENDERER, bits & 1);
            r.set_u8(GLIDE, (bits & 2) as u8);
            r.set_u8(THRASH, (bits & 4) as u8);
            lock(r, h);
            assert_eq!((r.u32(RENDERER), r.u8(GLIDE), r.u8(THRASH)), (0, 0, 0));
            clear_back(r, h, 0);
            assert_eq!(r.u16(SECOND), 0xabc1);
            unlock(r, h);
        }
    });
}
