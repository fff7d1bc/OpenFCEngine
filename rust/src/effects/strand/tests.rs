use super::*;
use crate::{
    effects::{DEFINITION, WIDTH},
    records::fixture,
};
use std::cell::{Cell, RefCell};
const A: u32 = 0x490000;
const B: u32 = A + 0x200;
const OWNER: u32 = A + 0x500;
const DEF: u32 = OWNER + 0x100;
const BLOCK: u32 = OWNER + 0x500;

struct Arena<'a> {
    r: Records<'a>,
    count: Cell<u32>,
    fail: u32,
    hits: RefCell<Vec<(u32, u16)>>,
    freed: RefCell<Vec<u32>>,
}

impl Storage for Arena<'_> {
    fn allocate(&self, bytes: u32, route: Route) -> u32 {
        assert!(bytes <= 256);
        assert_eq!(route, Route::High);
        let i = self.count.get();
        self.count.set(i + 1);
        if i == self.fail { 0 } else { BLOCK + 256 * i }
    }
    fn free(&self, key: u32) {
        self.freed.borrow_mut().push(key);
    }
    fn floor(&self, _: Vec3) -> i32 {
        panic!("unexpected floor")
    }
}

impl Events for Arena<'_> {
    fn primary(&self) -> u32 {
        1
    }
    fn secondary(&self) -> u32 {
        3
    }
    fn contact(&self, actor: Actor, amount: u16) {
        self.hits.borrow_mut().push((actor.key(), amount));
        // Contact happens while the strand is still being constructed.
        assert_eq!(self.r.u32(LIST), 0);
        self.r.set_u16(BLOCK + 2 * 256 + DAMAGE, 37);
    }
    fn ranked(&self, _: Vec3, _: i32) -> i32 {
        4096
    }
}

fn run(fail: u32, f: impl FnOnce(World<'_, Arena<'_>>)) {
    fixture(0x480000, 0xb0000, |r| {
        let host = Arena {
            r,
            count: Cell::new(0),
            fail,
            hits: RefCell::default(),
            freed: RefCell::default(),
        };
        f(World { r, host });
    });
}

#[test]
fn hit_updates_the_next_damage_and_retirement_waits_a_visit() {
    run(u32::MAX, |w| {
        let r = w.r;
        r.set_u8(A + 22, 2);
        let head = w.actor_endpoint(A, 0, 255, 0, 16, 4);
        let tail = w.actor_endpoint(B, 0, 255, 0, 24, 4);
        let mut style = Style::new(3, [255, 96, 0], 16, 0, 0);
        style.damage = 22;
        let key = w.build_strand(head, tail, style);
        assert_eq!(*w.host.hits.borrow(), [(A, 1000), (B, 37)]);
        assert_eq!(r.u32(LIST), key);
        w.update_strands(8);
        assert_eq!(r.u16(key + FLAGS) & (ARMED | MARKED), ARMED);
        r.set_u32(B + 8, 1);
        w.update_strands(8);
        assert_eq!(r.u32(tail), 0);
        assert_ne!(r.u16(key + FLAGS) & MARKED, 0);
        assert_eq!(r.u32(LIST), key);
        w.update_strands(1);
        assert_eq!(r.u32(LIST), 0);
        assert_eq!(w.host.freed.borrow().last(), Some(&key));
    });
}

#[test]
fn rollback_owns_both_ends_and_every_allocated_lane() {
    for fail in 0..8 {
        run(fail, |w| {
            let first = w.fixed_endpoint(|_| 0, 0, 4, 0);
            let second = w.fixed_endpoint(|_| 5, 0, 4, 0);
            let mut style = Style::new(3, [1; 3], 16, 0, 5);
            style.rows = 2;
            assert_eq!(w.build_strand(first, second, style), 0);
            let mut actual = w.host.freed.take();
            actual.sort_unstable();
            let expected: Vec<_> = (0..w.host.count.get())
                .filter(|&n| n != fail)
                .map(|n| BLOCK + 256 * n)
                .collect();
            assert_eq!(actual, expected);
            assert_eq!(w.r.u32(LIST), 0);
        });
    }
}

#[test]
fn failed_replacement_keeps_the_old_strand_unmarked_until_both_ends_exist() {
    run(1, |w| {
        let r = w.r;
        let old = A;
        r.set_u32(OWNER + DEFINITION, DEF);
        r.set_u32(OWNER + 100, old);
        r.set_u16(OWNER + WIDTH, 18);
        assert_eq!(w.strand_method(OWNER, 0), Some(0));
        assert_eq!(r.u32(OWNER + 100), 0);
        assert_eq!(r.u16(old + FLAGS), 0);
        assert_eq!(w.host.freed.take(), [BLOCK]);
        r.set_u32(LIST, old);
        drain(r);
        assert_eq!(r.u16(old + FLAGS), MARKED);
        assert_eq!(r.u32(LIST), 0);
    });
}

#[test]
fn endpoint_bits_share_floor_mode_but_only_the_second_selects_a_random_vertex() {
    for bits in 0..=u16::MAX {
        for palette in [0, 128] {
            let (a, b, style) = settings(bits, palette);
            let shared = bits & 1 | if bits & 32 != 0 { 8 } else { 0 };
            assert_eq!(a, shared | if bits & 4 != 0 { 2 } else { 0 });
            assert_eq!(b, shared | if palette & 128 != 0 { 16 } else { 0 });
            assert_eq!(
                style,
                2 | if bits & 2 != 0 { 0x2000 } else { 0 } | if bits & 64 != 0 { 32 } else { 0 }
            );
        }
    }
}
