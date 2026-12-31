use super::*;
use crate::{actors::fields, records::fixture};

const NODE: u32 = 0x4b0000;
const GUN: u32 = NODE + 0x100;
const ENEMY: u32 = NODE + 0x200;
const MODEL: u32 = NODE + 0x300;
const OWNER: u32 = NODE + 0x400;
const LINK: u32 = NODE + 0x500;
const LEAF: u32 = NODE + 0x600;

#[derive(Default)]
struct Log {
    requests: usize,
    accept_chain: bool,
    hits: Vec<u32>,
    finals: u32,
}

impl Effects for Log {
    fn impact(&mut self, r: Records<'_>, _: u32, actor: Actor, impact: Impact) {
        assert_eq!(impact.source, GUN);
        assert_eq!(impact.id, u32::from(r.u16(GUN + fields::NUMBER)));
        self.hits.push(actor.key());
    }
}

impl Host for Log {
    fn center(&mut self, _: Records<'_>, _: u32) -> Vec3 {
        [0; 3]
    }
    fn take(&mut self, _: Records<'_>, pool: u32) -> u32 {
        assert!(matches!(pool, POINTS | CHAINS));
        NODE
    }
    fn request(
        &mut self,
        source: u32,
        _: u8,
        placement: Option<&[u32; 19]>,
        bank: bool,
        handler: u32,
    ) -> u32 {
        self.requests += 1;
        if source == 0 {
            if let Some(data) = placement
                && data[18] == 12 << 8
            {
                assert!(bank);
                assert_eq!(handler, NODE + HANDLER);
                assert_eq!(&data[7..16], &[11, 12, 13, 14, 15, 16, 17, 18, 19]);
                return if self.accept_chain { OWNER } else { 0 };
            }
            return 0;
        }
        assert!(bank);
        assert_eq!(placement.unwrap()[17], MODEL);
        assert_eq!(handler, NODE + HANDLER);
        OWNER
    }
    fn trace(&mut self, _: Records<'_>, _: Vec3, _: Vec3) -> Option<Vec3> {
        None
    }
    fn timeout(&mut self, _: Records<'_>, _: u32, _: u32) {
        self.finals += 1;
    }
}

#[test]
fn the_named_recipient_can_receive_a_second_hit_before_stop() {
    fixture(0x4a0000, 0x80000, |r| {
        let mut log = Log::default();
        r.set_u32(PLAYER_COUNT, 1);
        r.set_u8(GUN + fields::CLASS, PLAYER);
        r.set_u16(GUN + fields::NUMBER, 0x9005);
        r.set_u32(GUN + fields::ID, 0x11010);
        r.set_u32(ENEMY + fields::ID, 0x31010);
        r.set_u8(ENEMY + fields::CLASS, 25);
        r.active().set_count(1);
        r.active().set(0, Actor::at(ENEMY));
        Shot {
            source: GUN,
            parent: GUN,
            target: ENEMY,
            model: MODEL,
            socket: 0,
            amount: GUN + 64,
        }
        .start(r, &mut log);
        assert_eq!(r.u32(NODE + 16), 0x31010);
        assert_eq!(r.u32(NODE + 20), 0x11010);
        r.set_u32(OWNER + DEFINITION, MODEL);
        r.set_u8(MODEL + 4, 0x57);
        r.set_u32(OWNER + ATTACHMENT, LINK);
        r.set_u32(LINK + 72, NODE + HANDLER);
        r.set_u32(OWNER + FIRST_LEAF, LEAF);
        r.set_u32(LEAF, LEAF + 64);
        r.set_u16(LEAF + RADIUS, 256);
        r.set_u16(LEAF + 64 + RADIUS, 256);
        r.set_u8(NODE + POINT_FLAGS, STOP_ON_HIT);
        Kind::Point.call(r, &mut log, OWNER, 1, 50, 0);
        assert_eq!(log.hits, [ENEMY, ENEMY]);
        assert_eq!(r.u8(LEAF + LIFE), 10);
        assert_eq!(r.u8(LEAF + 64 + LIFE), 0);
        assert_eq!(log.finals, 0);
        Kind::Point.call(r, &mut log, OWNER, 1, 1, 0);
        assert_eq!(log.finals, 1);
        Kind::Chain.call(r, &mut log, OWNER, 2, 0, 0);
        assert_eq!(r.u8(NODE + CHAIN_FLAGS), RELEASE);
    });
}

#[test]
fn deadlines_expire_only_on_crossing_zero() {
    fixture(NODE, 96, |r| {
        let request = Request { r, node: NODE };
        let ticks = [0, 1, 16, 17, 50, 150, i32::MAX as u32, 0x80000000, u32::MAX];
        for start in ticks {
            for elapsed in ticks {
                r.set_u32(NODE + REMAINING, start);
                let live = start <= i32::MAX as u32;
                let end = if live {
                    (i64::from(start) - i64::from(elapsed)) as u32
                } else {
                    start
                };
                let expired = request.expire(elapsed);
                assert_eq!(expired, live && end > i32::MAX as u32);
                if expired {
                    assert!(!request.expire(elapsed));
                }
                assert_eq!(r.u32(NODE + REMAINING), end);
            }
        }
    });
}

#[test]
fn products_round_before_radius_tests_and_again_before_projection() {
    for radius in -65536..=65534 {
        let square = i64::from(radius) * i64::from(radius);
        assert_eq!(radius_square(radius), (square as i32).div_euclid(256));
    }
    assert_eq!(square([200, -200, 0]), 0);
    assert_eq!(square([4096, 0, 0]), radius_square(256));
    assert!(square([4095, 0, 0]) < radius_square(256));
    let values = [
        0,
        1,
        15,
        16,
        17,
        2048,
        4095,
        4096,
        65536,
        0x12345678,
        i32::MAX,
        i32::MIN,
        i32::MIN + 1,
        -65536,
        -32768,
        -17,
        -16,
        -15,
        -1,
    ];
    for dot in values {
        for scale in values {
            let full = i64::from(dot) * i64::from(scale);
            assert_eq!(product(dot, scale), full.div_euclid(65536) as i32);
            let scaled = i64::from(dot).div_euclid(16) * i64::from(scale);
            assert_eq!(project(dot, scale), (scaled as i32).div_euclid(4096));
        }
    }
}

#[test]
fn a_full_chain_never_appends_an_eleventh_target() {
    fixture(NODE, 96, |r| {
        let request = Request { r, node: NODE };
        for count in 0..=u8::MAX {
            for candidate in 0..=10 {
                for index in 0..10 {
                    r.set_u32(NODE + TARGETS + 4 * index, 100 + index);
                }
                r.set_u8(NODE + TARGET_COUNT, count);
                let actor = Actor::at(100 + u32::from(candidate)).unwrap();
                let new = count < 10 && candidate >= count;
                assert_eq!(request.remember(actor), new);
                assert_eq!(r.u8(NODE + TARGET_COUNT), count + u8::from(new));
                if new {
                    assert_eq!(r.u32(NODE + TARGETS + 4 * u32::from(count)), actor.key());
                }
            }
        }
    });
}

#[test]
fn signed_wall_counter_advances_per_contact_even_when_allocation_fails() {
    fixture(0x4a0000, 0x20000, |r| {
        let request = Request { r, node: NODE };
        let mut log = Log::default();
        let wait = NODE + WALL_WAIT;
        let actor = Actor::at(ENEMY).unwrap();
        r.set_u32(NODE + SOURCE, GUN);
        r.set_u16(LEAF + RADIUS, 256);
        for value in 0..=u8::MAX {
            r.set_u8(NODE + POINT_FLAGS, value);
            request.point_contact(&mut log, actor, LEAF);
            assert_eq!(
                r.u8(NODE + POINT_FLAGS),
                if value & 4 != 0 { value | 8 } else { value }
            );
            r.set_u8(wait, value);
            let count = log.requests;
            request.wall(&mut log, LEAF, [0; 3]);
            let issued = value == 0 || value > 128;
            assert_eq!(log.requests, count + usize::from(issued));
            assert_eq!(r.u8(wait), if issued { 5 } else { value - 1 });
            assert_eq!(r.u32(PENDING), 0);
        }
        r.set_u8(wait, 0);
        for attempt in 1..=19 {
            let count = log.requests;
            request.wall(&mut log, LEAF, [0; 3]);
            assert_eq!(log.requests, count + usize::from(attempt % 6 == 1));
        }
    });
}

#[test]
fn chain_creation_can_fail_and_reuse_keeps_the_first_basis() {
    fixture(0x4a0000, 0x80000, |r| {
        let shot = |target, model, socket| Shot {
            source: GUN,
            parent: GUN,
            target,
            model,
            socket,
            amount: GUN + 64,
        };
        let mut log = Log::default();
        r.set_u8(GUN + 22, PLAYER);
        r.set_u32(GUN + 8, 0x8000_1020);
        r.set_u32(ENEMY + 8, 0x10022);
        r.set_u16(GUN + 64, 77);
        r.set_u8(GUN + 64 + 15, 7);
        let mode = MODES + 4 * (256 + 7);
        r.set_u8(mode, 0xac);
        for (model, socket) in [(0, 0), (MODEL, 128), (MODEL, 255)] {
            shot(0, model, socket).chain(r, &mut log);
        }
        assert_eq!(log.requests, 0);
        for lane in 0..9 {
            r.set_u32(MODEL + 4 + 4 * lane, 11 + lane);
        }
        shot(0, MODEL, 1).chain(r, &mut log);
        assert_eq!(r.u8(NODE + CHAIN_FLAGS), RELEASE);
        assert_eq!(r.u8(mode), 0xa9);
        assert_eq!(r.u32(NODE + REMAINING), 0);
        log.accept_chain = true;
        shot(0, MODEL, 1).chain(r, &mut log);
        assert_eq!(r.u8(NODE + CHAIN_FLAGS), 0);
        assert_eq!(r.u32(NODE + REMAINING), 150);
        assert_eq!(r.u16(NODE + AMOUNT), 77);
        assert_eq!(r.u32(NODE + 20), 0x8000_1020);
        r.set_u32(CHAINS + 4, NODE);
        r.set_u32(NODE + REMAINING, 1);
        r.set_u16(GUN + 64, 99);
        shot(ENEMY, 0, 255).chain(r, &mut log);
        assert_eq!(r.u32(NODE + TARGET), ENEMY);
        assert_eq!(r.u32(NODE + 16), 0x10022);
        assert_eq!(r.u32(NODE + REMAINING), 150);
        assert_eq!(r.u16(NODE + AMOUNT), 77);
        shot(0, 0, 255).chain(r, &mut log);
        assert_eq!(r.u32(NODE + TARGET), 0);
        assert_eq!(r.u32(NODE + 16), 0x10022);
        assert_eq!(log.requests, 2);
    });
}
