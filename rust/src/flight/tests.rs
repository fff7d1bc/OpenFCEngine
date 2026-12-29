use super::*;
use crate::records::fixture;

#[test]
fn search_miss_does_not_count_as_losing_a_target() {
    fixture(0x10000, 0x1000, |r| {
        let plane = Actor::at(0x10000).unwrap();
        let target = Actor::at(0x10500).unwrap();
        let link = plane.key() + TARGET;
        let saved = plane.key() + SAVED_ID;
        r.set_u32(target.key() + 8, 0x80000007);
        track(r, plane, Search::Completed(Some(target)), |_| panic!());
        assert_eq!(r.u32(link), target.key());
        assert_eq!(r.u32(saved), 0x80000007);
        r.set_u32(target.key() + 8, 7);
        track(r, plane, Search::Completed(None), |_| panic!());
        assert_eq!(r.u32(link), 0);
        assert_eq!(r.u32(saved), 0x80000007);
        track(r, plane, Search::Waiting, |_| panic!());
    });
}

#[test]
fn nonempty_link_compares_all_bits_even_for_a_retired_slot() {
    fixture(0x10000, 0x1000, |r| {
        let plane = Actor::at(0x10000).unwrap();
        let target = 0x10500;
        let link = plane.key() + TARGET;
        let saved = plane.key() + SAVED_ID;
        for id in [0, 0x00420007, 0x80420007] {
            r.set_u32(link, target);
            r.set_u32(saved, id);
            r.set_u32(target + 8, id);
            track(r, plane, Search::Waiting, |_| panic!());
            assert_eq!(r.u32(link), target);
            r.set_u32(target + 8, id ^ 0x80000000);
            let mut called = false;
            track(r, plane, Search::Waiting, |actor| {
                assert_eq!(actor, plane);
                assert_eq!(r.u32(link), target);
                assert_eq!(r.u32(saved), id);
                called = true;
            });
            assert!(called);
            assert_eq!(r.u32(link), 0);
            assert_eq!(r.u32(saved), id);
        }
    });
}
use crate::actors::{CLOCK, HEAD, pilots};
use core::cell::Cell;
use std::vec::Vec;

pub(super) const PLANE: u32 = 0x10000;
pub(super) const STATE_KEY: u32 = 0x11000;
pub(super) const MISSION: u32 = 0x13000;
pub(super) const PLAYER: u32 = 0x14000;
pub(super) const PICKUP: u32 = 0x15000;
pub(super) const SOURCE: u32 = 0x16000;

#[derive(Debug, PartialEq, Eq)]
pub(super) enum Event {
    Setup(u32, u32),
    Service(u32, u32),
    Script(u32),
    Impact(u8, u16),
    Retire(u32),
}

#[derive(Default)]
pub(super) struct World {
    pub draw: Cell<u32>,
    pub count: Cell<u32>,
    pub events: core::cell::RefCell<Vec<Event>>,
    pub floor: Cell<i32>,
}

impl Airspace for World {
    fn draw(&self) -> u32 {
        self.count.set(self.count.get() + 1);
        self.draw.get()
    }
    fn find(&self, _: Actor, _: Query) -> Option<Actor> {
        panic!("unexpected search")
    }
    fn floor(&self, _: u32) -> i32 {
        self.floor.get()
    }
    fn height(&self, _: u32) -> i32 {
        self.floor.get()
    }
    fn arm(&self, source: u32, controller: u32) {
        self.events
            .borrow_mut()
            .push(Event::Setup(source, controller));
    }
    fn service(&self, controller: u32, elapsed: u32, actor: Actor) {
        assert_eq!(actor.key(), PLANE);
        self.events
            .borrow_mut()
            .push(Event::Service(controller, elapsed));
    }
    fn script(&self, actor: Actor, program: u32) {
        assert_eq!(actor.key(), PLANE);
        self.events.borrow_mut().push(Event::Script(program));
    }
    fn impact(&self, actor: Actor, selector: u8, mask: u16) {
        assert_eq!(actor.key(), PLANE);
        self.events.borrow_mut().push(Event::Impact(selector, mask));
    }
    fn retire(&self, pickup: Actor) {
        self.events.borrow_mut().push(Event::Retire(pickup.key()));
    }
}

pub(super) fn with_plane(check: impl FnOnce(Aircraft<'_>, &World)) {
    fixture(PLANE, 0x520000 - PLANE as usize, |r| {
        r.set_u32(SESSION, MISSION);
        r.set_player(0, PLAYER);
        r.set_u32(HEAD, PLAYER);
        r.set_u32(CLOCK, 123);
        r.set_u32(PLAYER + pilots::BLOCK, PLAYER + 512);
        r.set_u16(PLAYER + 20, 87);
        r.set_u32(PLAYER + 8, 7);
        r.set_u8(PLAYER + 22, 1);
        r.set_u32(PLANE + 8, 101);
        r.set_u8(PLANE + 22, CAPTAIN);
        r.set_u16(PLANE + 28, 400);
        r.set_u16(PLANE + 30, 400);
        r.set_u32(PLANE + 40, 0x17000);
        r.set_u32(0x17000 + 52, 0x18000);
        r.set_u32(PLANE + STATE, STATE_KEY);
        r.set_u32(0x4a2b58, 0x20000);
        check(
            Aircraft {
                r,
                actor: Actor::at(PLANE).unwrap(),
            },
            &World::default(),
        );
    });
}

#[test]
fn countdown_sign_changes_only_after_storing_the_wrapped_halfword() {
    fixture(PLANE, 32, |r| {
        for word in 0..=u16::MAX {
            for elapsed in [0, 1, 8, 32768, 65535, 65536, u32::MAX] {
                r.set_u16(PLANE, word);
                let remaining = (u32::from(word) + 65536 - elapsed % 65536) % 65536;
                let left = countdown(r, PLANE, elapsed);
                assert_eq!(left as u16, r.u16(PLANE));
                assert_eq!(left as u16, remaining as u16);
                assert_eq!(left < 0, remaining >= 32768);
            }
        }
    });
}
