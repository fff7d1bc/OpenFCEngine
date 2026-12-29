use super::*;
use crate::records::fixture;
use core::cell::{Cell, RefCell};
use std::collections::VecDeque;

const POOL: u32 = 0x10000;
const NODE: u32 = 0x10100;
const ONE: u32 = 0x11000;
const TWO: u32 = 0x18000;
const ITEM: u32 = 0x21000;
const BUFFER: u32 = 0x25000;

#[derive(Default)]
struct Source {
    blocks: RefCell<VecDeque<u32>>,
    returns: RefCell<Vec<u32>>,
    calls: RefCell<Vec<u32>>,
    routes: RefCell<Vec<(u32, Route)>>,
    media: RefCell<Vec<(u32, u32)>>,
    rewrite: Cell<bool>,
}

impl Reader for Source {
    fn block(&self, previous: u32) -> Block {
        self.returns.borrow_mut().push(previous);
        Block {
            id: self.blocks.borrow_mut().pop_front().unwrap_or_default(),
            nodes: POOL,
        }
    }
    fn packet(&self, id: u32, key: u32) {
        self.media.borrow_mut().push((id, key));
    }
    fn media(&self, kind: u32) -> u32 {
        self.media.borrow_mut().push((0, kind));
        BUFFER
    }
    fn finish(&self, resource: u32, kind: u32) {
        self.media.borrow_mut().push((resource, kind));
    }
    fn program(&self, r: Records<'_>, key: u32) -> u32 {
        self.calls.borrow_mut().push(key);
        if self.rewrite.get() {
            let header = ONE + PAYLOAD;
            r.set_u32(header + 48, 12);
            r.set_u32(header + TAG, CACT);
        }
        r.u32(key)
    }
    fn allocate(&self, bytes: u32, route: Route) -> u32 {
        let mut routes = self.routes.borrow_mut();
        let item = ITEM + 128 * routes.len() as u32;
        routes.push((bytes, route));
        item
    }
}

fn batch(blocks: &[u32], run: impl FnOnce(Records<'_>, Source, Cursor)) {
    fixture(0x10000, 0x20000, |r| {
        let source = Source::default();
        source.blocks.borrow_mut().extend(blocks);
        r.set_u32(POOL + 12, 2);
        r.set_u32(POOL + 16, NODE);
        r.set_u32(NODE, NODE + 8);
        run(r, source, Cursor::empty());
    })
}

fn header(r: Records<'_>, key: u32, class: u32, tag: u32, bytes: u32) -> u32 {
    r.set_u32(key, SHOC);
    r.set_u32(key + 4, 64);
    r.set_u32(key + 16, SHDR);
    r.set_u32(key + CLASS, class);
    r.set_u32(key + TAG, tag);
    r.set_u32(key + LENGTH, bytes);
    r.set_u32(key + 48, 4);
    r.set_u32(key + PROGRAMS, 1);
    key + 64
}
fn data(r: Records<'_>, key: u32, value: u32) -> u32 {
    r.set_u32(key, SHOC);
    r.set_u32(key + 4, 24);
    r.set_u32(key + 16, SDAT);
    r.set_u32(key + 20, value);
    key + 24
}

#[test]
fn the_condition_can_replace_the_route_but_not_the_preparation_pointer() {
    batch(&[ONE], |r, source, mut cursor| {
        let p = ONE + PAYLOAD;
        source.rewrite.set(true);
        data(r, header(r, p, 0, CBMP, 4), 9);
        cursor.poll(r, &source, |key| assert_eq!(key, ITEM));
        assert_eq!(*source.calls.borrow(), [p + 56, p + 60]);
        assert_eq!(*source.routes.borrow(), [(52, Route::Actor)]);
        assert_eq!(r.u32(ITEM + CLASS), 3);
        assert_eq!(r.u32(r.u32(ITEM)), 9);
    });
}

#[test]
fn a_rejected_header_preserves_the_previous_partial_resource_across_visits() {
    batch(&[ONE, 0, TWO], |r, source, mut cursor| {
        let first = ONE + PAYLOAD;
        data(r, header(r, first, 2, CPYR, 8), 73);
        let second = TWO + PAYLOAD;
        let payload = header(r, second, 3, CACT, 4);
        r.set_u32(second + PROGRAMS, 0x100);
        data(r, payload, 55);
        cursor.poll(r, &source, |_| panic!());
        let mut received = Vec::new();
        cursor.poll(r, &source, |key| received.push(key));
        assert_eq!(*source.returns.borrow(), [0, ONE, 0, TWO]);
        assert_eq!(
            *source.calls.borrow(),
            [first + 56, first + 60, second + 56]
        );
        assert_eq!(*source.routes.borrow(), [(56, Route::High)]);
        assert_eq!(received, [ITEM]);
        assert_eq!([r.u32(ITEM + 48), r.u32(ITEM + 52)], [73, 55]);
    });
}

#[test]
fn inline_programs_are_aligned_together_and_nodes_return_after_the_last_block() {
    batch(&[ONE, TWO], |r, source, mut cursor| {
        let p = ONE + PAYLOAD;
        let payload = header(r, p, 2, CSAC, 4);
        r.set_u32(p + 48, 2);
        r.set_u32(p + 52, 3);
        r.set_u32(p + 60, 0x12345678);
        data(r, payload, 19);
        let next = data(r, header(r, TWO + PAYLOAD, 0, CBMP, 4), 20);
        data(r, header(r, next, 0, 0, 4), 21);
        let mut received = Vec::new();
        cursor.poll(r, &source, |key| {
            assert_eq!(*source.returns.borrow(), [0, ONE, TWO]);
            received.push(key);
        });
        assert_eq!(received, [ITEM, ITEM + 128]);
        assert_eq!(
            *source.routes.borrow(),
            [(68, Route::Low), (52, Route::High), (52, Route::Heap)]
        );
        assert_eq!(r.u32(ITEM + 60), 0x12345678);
        assert_eq!(r.u32(ITEM + 64), 19);
        assert_eq!(source.calls.borrow().len(), 4);
        assert_eq!(r.u32(POOL + 12), 2);
        assert_eq!(r.u32(POOL + 16), NODE + 8);
        assert_eq!(r.u32(NODE + 8), NODE);
    });
}

#[test]
fn the_media_buffers_remain_outside_the_resource_queue() {
    batch(&[ONE, TWO], |r, source, mut cursor| {
        let p = ONE + PAYLOAD;
        r.set_u32(p, CTRL);
        r.set_u32(p + 4, 24);
        r.set_u32(p + 24, MSIC);
        r.set_u32(p + 28, MUSIC_HEADER);
        let tail = data(r, header(r, p + 24 + MUSIC_HEADER, VOICE, 0, 4), 42);
        r.set_u32(tail, FILL);
        r.set_u32(tail + 4, 8);
        let after = data(r, header(r, TWO + PAYLOAD, PORTRAIT, 0, 4), 89);
        r.set_u32(after, MSIC);
        r.set_u32(after + 4, BLOCK_BYTES);
        cursor.poll(r, &source, |_| panic!());
        assert_eq!(
            *source.media.borrow(),
            [
                (ONE, p),
                (ONE, p + 24),
                (0, VOICE),
                (BUFFER, VOICE),
                (0, PORTRAIT),
                (BUFFER, PORTRAIT)
            ]
        );
        assert_eq!(r.u32(ONE + CONSUMED), BLOCK_BYTES);
        assert_eq!(r.u32(TWO + CONSUMED), 88);
        assert_eq!(r.u32(BUFFER + 48), 89);
        assert!(source.routes.borrow().is_empty());
    });
}
