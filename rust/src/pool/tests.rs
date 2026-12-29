use super::*;
use crate::records::fixture;
use core::cell::Cell;
const BASE: u32 = 0x480000;
const TABLE: u32 = BASE + 0x100;
const BODY: u32 = BASE + 0x2000;
const EXTRA: u32 = BASE + 0x340000;
struct Pages {
    requests: Cell<u32>,
    released: Cell<u32>,
    capacity: u32,
}
impl Pages {
    fn new(capacity: u32) -> Self {
        Self {
            requests: Cell::new(0),
            released: Cell::new(0),
            capacity,
        }
    }
}
impl Storage for Pages {
    fn reserve(&self, size: u32) -> u32 {
        self.requests.set(self.requests.get() + 1);
        match size {
            TABLE_BYTES => TABLE,
            4128 => EXTRA,
            _ if size == self.capacity => BODY,
            _ => 0,
        }
    }
    fn release(&self, start: u32) {
        self.released.set(start);
    }
}

#[test]
fn retry_smaller_buffers_and_tear_down_only_once() {
    let mut arena = Arena::empty();
    let pages = Pages::new(MISSION_BYTES - 4096);
    assert!(arena.begin(&pages));
    assert_eq!(pages.requests.get(), 3);
    assert!(!arena.begin(&pages));
    arena.end(&pages);
    assert_eq!(pages.released.get(), TABLE);
    pages.released.set(0);
    arena.end(&pages);
    assert_eq!(pages.released.get(), 0);
    let no_space = Pages::new(0);
    assert!(!arena.begin(&no_space));
    assert_eq!(no_space.released.get(), TABLE);
}

#[test]
fn preserve_pool_classes_but_reject_wrapped_or_empty_layouts() {
    assert_eq!(layout(2, 7), Some((8, 36)));
    assert_eq!(layout(1, 0), None);
    assert_eq!(layout(u32::MAX, 360), None);
    assert_eq!(layout(8, u32::MAX), None);
    assert_eq!(Route::from_code(4), None);
    fixture(BASE, 0x350000, |r| {
        let mut a = Arena::empty();
        let storage = Pages::new(MISSION_BYTES);
        assert!(a.begin(&storage));
        a.reset(r, &storage);
        for (pool, count, width) in [(SMALL, 400, 252), (MEDIUM, 150, 280), (LARGE, 150, 360)] {
            let at = a.pools[pool];
            for n in (0..count).rev() {
                assert_eq!(
                    a.allocate(r, &storage, 4, Route::Actor),
                    at + HEADER + n * width
                );
            }
            assert_eq!(take(r, at), 0);
        }
        let first = a.allocate(r, &storage, 4, Route::Actor);
        assert_eq!(first, BODY + MISSION_BYTES - 4);
        a.free_record(r, &storage, first);
        assert_eq!(a.allocate(r, &storage, 4, Route::High), first);
        a.release_pools(r, &storage);
        a.end(&storage);
    });
}

#[test]
fn fragmented_directory_can_grow_without_moving_an_actor() {
    fixture(BASE, 0x350000, |r| {
        let pages = Pages::new(MISSION_BYTES);
        let mut a = Arena::empty();
        assert!(a.begin(&pages));
        a.reset(r, &pages);
        let keys: [u32; 600] = core::array::from_fn(|i| {
            let block = a.allocate(r, &pages, 8, Route::Low);
            r.set_u32(block, i as u32);
            block
        });
        for i in (0..600).step_by(2) {
            a.free_record(r, &pages, keys[i]);
        }
        assert!(a.crowded());
        assert_eq!(pages.released.get(), TABLE);
        for i in (1..600).step_by(2) {
            assert_eq!(r.u32(keys[i]), i as u32);
            a.free_record(r, &pages, keys[i]);
        }
        assert!(!a.crowded());
        assert_eq!(a.allocate(r, &pages, 600 * 12 - 4, Route::Low), keys[0]);
        a.end(&pages);
        assert_eq!(pages.released.get(), EXTRA);
    });
}

#[test]
fn ordered_holes_keep_the_cursor_when_an_exact_fit_merges() {
    fixture(BASE, 0x4000, |r| {
        let pages = Pages::new(0);
        let mut h = Holes::new(TABLE, TABLE_BYTES);
        h.reset(r, BODY, 64);
        for i in 0..8 {
            assert_eq!(h.reserve(r, 8, false), Some(BODY + i * 8));
        }
        assert_eq!(h.reserve(r, 4, true), None);
        h.restore(r, &pages, BODY + 8, 8);
        h.restore(r, &pages, BODY + 24, 8);
        h.restore(r, &pages, BODY + 16, 8);
        assert_eq!(h.reserve(r, 24, false), Some(BODY + 8));
        assert_eq!(h.reserve(r, 4, false), None);
        h.restore(r, &pages, BODY, 64);
        assert_eq!(h.reserve(r, 16, true), Some(BODY + 48));
        assert_eq!(h.reserve(r, 48, false), Some(BODY));
    });
}
