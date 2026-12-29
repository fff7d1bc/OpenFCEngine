use super::*;
use crate::records::fixture;
use core::cell::Cell;

const A: u32 = 0x480100;
const GRAPH: Graph = Graph(A + 512);
const CONFIG: u32 = A + 768;
const ENTRY: u32 = A + 816;
const TARGET_A: u32 = A + 1024;
const TARGET_B: u32 = A + 1280;

#[derive(Default)]
struct Road {
    draws: Cell<u32>,
    searches: Cell<u32>,
    retired: Cell<bool>,
}
impl Services for Road {
    fn draw(&self) -> u32 {
        self.draws.set(self.draws.get() + 1);
        12
    }
    fn find(&self, r: Records<'_>, actor: Actor, query: Query) -> Option<Actor> {
        assert_eq!(actor.key(), A);
        assert_eq!(query.field, 4);
        assert_eq!(query.value, 2);
        assert_eq!(r.u32(A + super::super::ROUTE + TARGET), 0);
        self.searches.set(self.searches.get() + 1);
        Actor::at(TARGET_B)
    }
    fn retire(&self, _: Records<'_>, _: Actor) {
        self.retired.set(true);
    }
    fn pose(&self, _: Records<'_>, _: Actor) {
        panic!()
    }
    fn floor(&self, _: Records<'_>, _: Vec3) -> i32 {
        panic!()
    }
    fn wreckage_motion(&self, _: i32) {
        panic!()
    }
}

fn road(r: Records<'_>) -> Route<'_> {
    let route = Route::new(r, A + super::super::ROUTE, Actor::at(A).unwrap());
    r.set_u32(ENTRY, GRAPH.0 - 12);
    r.set_u16(GRAPH.0 + 2, 3);
    for i in 0..3 {
        let node = GRAPH.node(i);
        r.set_u32(node, 0xffff_fffc);
        r.set_u16(node + TAIL, 0xffc0);
        r.set_u16(node + POINT, (i * 64) as u16);
    }
    r.set_u32(GRAPH.node(0), (1 << 22) | 0x003f_fffc);
    r.set_u16(CONFIG + 2, 300);
    route
}

#[test]
fn the_threshold_draw_precedes_cached_identity_and_node_selection() {
    fixture(0x480000, 65536, |r| {
        let route = road(r);
        let host = Road::default();
        route.start(&host, CONFIG, ENTRY);
        assert_eq!((route.get(CURRENT), host.draws.get()), (1, 1));
        route.set(SELECTOR, 2);
        route.set(THRESHOLD, 13);
        route.set_flags(4 << 24);
        r.set_u32(route.base + TARGET, TARGET_A);
        r.set_u32(TARGET_A + 8, 56);
        r.set_u32(TARGET_B + 8, 99);
        r.set_u32(route.base + TARGET_ID, 56);
        // Return and onward exits. The previous node is excluded.
        r.set_u32(GRAPH.node(1), (2 << 22) | 0xffc);
        assert_eq!(route.choose(&host, 1), 2);
        assert_eq!((host.searches.get(), host.draws.get()), (0, 3));
        route.set(THRESHOLD, 12);
        assert_eq!(route.choose(&host, 1), 2);
        assert_eq!((host.searches.get(), host.draws.get()), (1, 4));
        assert_eq!(r.u32(route.base + TARGET_ID), 99);
        r.set_u32(TARGET_B + 8, 0x8000_0063);
        assert_eq!(route.choose(&host, 1), 2);
        assert_eq!((host.searches.get(), host.draws.get()), (1, 5));
        assert_eq!(r.u32(route.base + TARGET_ID), 99);
    });
}

#[test]
fn an_exact_timer_expiry_keeps_the_old_target_until_a_later_decision() {
    fixture(0x480000, 65536, |r| {
        let route = road(r);
        let host = Road::default();
        route.start(&host, CONFIG, ENTRY);
        route.set_speed(8);
        route.set(TARGET_SPEED, 8);
        route.set(TIMER, -4);
        assert_eq!(route.update(&host, 4), MOVED);
        assert_eq!((route.progress(), route.get(TARGET_SPEED)), (32, 8));
        route.set(TIMER, 3);
        assert_eq!(route.update(&host, 4), MOVED);
        assert_eq!((route.progress(), route.get(TARGET_SPEED)), (64, 16));
        assert_eq!(route.get(NEXT), NO_SUCCESSOR);
        route.set_flags(RETIRE_AT_END);
        route.set_progress((64 << 8) - 8);
        assert_eq!(route.update(&host, 1), 0);
        assert!(host.retired.get());
    });
}

#[test]
fn traffic_saturates_but_same_node_departure_is_not_elided() {
    fixture(0x480000, 65536, |r| {
        let _ = road(r);
        let slot = GRAPH.node(1) + TAIL;
        for tail in 0..=u8::MAX {
            r.set_u8(slot, tail);
            GRAPH.occupy(r, 1, false);
            let left = if tail & 15 == 0 { tail } else { tail - 1 };
            assert_eq!(r.u8(slot), left);
            GRAPH.occupy(r, 1, true);
            assert_eq!(r.u8(slot), left + 1);
            r.set_u8(slot, tail);
            GRAPH.occupy(r, 1, true);
            assert_eq!(r.u8(slot), if tail & 15 == 15 { tail } else { tail + 1 });
        }
        let sentinel = GRAPH.node(-1) + TAIL;
        r.set_u8(sentinel, 7);
        GRAPH.occupy(r, -1, false);
        assert_eq!(r.u8(sentinel), 7);
    });
}
