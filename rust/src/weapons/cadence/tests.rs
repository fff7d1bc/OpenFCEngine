use super::*;
use crate::{
    actors::{fields, messages::slot},
    records::fixture,
};
use std::cell::RefCell;

const SOURCE: u32 = 0x491000;
const TARGET_KEY: u32 = SOURCE + 512;
const SETTINGS: u32 = SOURCE + 1024;
const W: u32 = SETTINGS + 32;
const EXPR: u32 = W + 64;

struct Controller<'a> {
    records: Records<'a>,
    events: RefCell<Vec<&'static str>>,
}
impl Events for Controller<'_> {
    fn compacting(&self, a: Actor, index: u32) {
        assert_eq!(a.key(), SOURCE);
        assert!(self.records.u8(slot(a, index)) != 0);
        self.events.borrow_mut().push("remove");
    }
    fn draw(&self) -> u32 {
        self.events.borrow_mut().push("draw");
        self.records.set_u16(W + TICKS, 10);
        7
    }
    fn announce(&self, r: Records<'_>, script: u32, dead: bool, number: u32, source: Actor) {
        if number == 0 {
            assert_eq!((script, dead, source.key()), (EXPR, false, SOURCE));
            assert_eq!((r.u32(W + TARGET), r.u32(W + TARGET_ID)), (0, 7));
            self.events.borrow_mut().push("loss");
            // Select the new occupant of the same slot and toggle automatic searches.
            r.set_u32(W + TARGET, TARGET_KEY);
            r.set_u32(W + TARGET_ID, r.u32(TARGET_KEY + fields::ID));
            r.set_u16(W + FLAGS, r.u16(W + FLAGS) ^ REFRESH);
            return;
        }
        assert_eq!(
            (script, dead, number, source.key()),
            (EXPR, true, 38, SOURCE)
        );
        self.events.borrow_mut().push("script");
        let id = r.u32(TARGET_KEY + fields::ID);
        r.set_u32(TARGET_KEY + fields::ID, id + 0x10000);
    }
    fn retained(&self, _: Records<'_>, _: Actor, _: Actor, _: u32, _: u32) -> bool {
        self.events.borrow_mut().push("retain");
        true
    }
    fn find(&self, r: Records<'_>, _: Actor, query: Query) -> Option<Actor> {
        self.events.borrow_mut().push("find");
        assert_eq!(r.u16(W + COUNTDOWN), period(-32));
        match query.field {
            1 => Actor::at(TARGET_KEY),
            2 => {
                r.set_u16(W + FLAGS, 0);
                None
            }
            3 => {
                r.set_u16(W + FLAGS, REFRESH);
                r.set_u32(W + TARGET, TARGET_KEY);
                None
            }
            5 => {
                // The search returns the same slot with a different occupant.
                r.set_u32(TARGET_KEY + fields::ID, 0x20007);
                Actor::at(TARGET_KEY)
            }
            _ => None,
        }
    }
    fn fire(&self, _: Records<'_>, _: u32, _: Actor, _: u32, commit: u8) -> u8 {
        self.events.borrow_mut().push("fire");
        commit
    }
}

fn setup(f: impl FnOnce(Records<'_>, Actor, &Controller<'_>)) {
    fixture(0x480000, 0x90000, |r| {
        let actor = Actor::at(SOURCE).unwrap();
        r.active().set_limit(10);
        r.set_u32(COUNT, 1);
        r.set_u8(TABLE, 42);
        r.set_u8(TABLE + ACTION, 1);
        r.set_u16(TABLE + INITIAL_CHARGES, 65535);
        r.set_u16(TABLE + BURST, 1);
        r.set_u16(TABLE + SHOT_TIME, (-3i16) as u16);
        r.set_u16(SETTINGS, 42);
        r.set_u16(SETTINGS + 2, ALTERNATE);
        r.set_u16(SETTINGS + 8, 4096);
        r.set_u16(SETTINGS + 10, (-2i16) as u16);
        r.set_u16(SETTINGS + 14, (-32i16) as u16);
        initialize(r, SETTINGS, W);
        assert_eq!(
            (r.u32(W + ACQUIRE), r.u32(W + RETAIN)),
            (0xffff0000, 0xffff0000)
        );
        let host = Controller {
            records: r,
            events: RefCell::default(),
        };
        f(r, actor, &host);
    });
}

#[test]
fn signed_intervals_and_draws_cover_every_halfword() {
    for units in i16::MIN..=i16::MAX {
        let magnitude = u32::from(units.unsigned_abs());
        let scaled = (magnitude * 4096 / 218) as u16;
        assert_eq!(
            period(units),
            if units < 0 {
                scaled.wrapping_neg()
            } else {
                scaled
            }
        );
        for value in [0, u32::MAX] {
            let mut used = false;
            let spent = delay(units, || {
                used = true;
                value
            });
            assert_eq!(used, units < 0);
            let expected = if units < 0 {
                value - (value / magnitude) * magnitude + magnitude / 2
            } else {
                magnitude
            };
            assert_eq!(u32::from(spent), expected);
        }
    }
}

#[test]
fn reserve_precedes_commands_and_draw_observes_an_alternated_socket() {
    setup(|r, actor, host| {
        for (limit, active, allowed) in [
            (22, 13, false),
            (23, 13, true),
            (0, 1, false),
            (3, 0xfffffff8, true),
            (0x80000012, 3, false),
            (0x80000002, 3, true),
        ] {
            r.active().set_limit(limit);
            r.active().set_count(active);
            assert_eq!(room(r), allowed);
        }
        r.active().set_limit(12);
        r.set_u8(slot(actor, 0), 30);
        assert_eq!(update(r, host, W, 1, actor, 0, 1), 0);
        assert_eq!(r.u8(slot(actor, 0)), 30);
        for code in 0..=u8::MAX {
            r.set_u16(slot(actor, 0), u16::from(code) | (42 << 8));
            commands(r, host, W, actor);
            let consumed = matches!(code, 30..=35 | 38);
            assert_eq!(host.events.take().len(), usize::from(consumed));
            assert_eq!(r.u8(slot(actor, 0)), if consumed { 0 } else { code });
            if matches!(code, 31..=35) {
                assert_eq!(r.u8(W + FIELD), code - 30);
            }
        }
        r.set_u8(W + FIELD, 0);
        r.active().set_limit(13);
        r.set_u8(W + SOCKET, 2);
        assert_eq!(update(r, host, W, 0, actor, 0, 255), 255);
        assert_eq!(host.events.take(), ["draw", "fire"]);
        assert_eq!(
            (r.u16(W + TICKS), r.u8(W + SOCKET), r.u16(W + SHOTS)),
            (8, 255, 0)
        );
        assert_eq!(update(r, host, W, 400, actor, 0, 1), 1);
        assert_eq!(host.events.take(), ["fire"]);
        assert_eq!(r.u16(W + TICKS), 8);
    });
}

#[test]
fn loss_script_can_enable_or_skip_a_search_after_retargeting() {
    setup(|r, actor, host| {
        r.set_u32(SOURCE + SCRIPT, EXPR);
        r.set_u8(EXPR, 1);
        r.set_u8(W + PENDING, 1);
        r.set_u8(W + FIELD, 4); // A search misses.
        r.set_u16(W + FLAGS, NOTIFY_LOSS);
        r.set_u32(W + TARGET_ID, 7);
        r.set_u32(TARGET_KEY + fields::ID, 0x10007);

        // An empty slot with a saved ID does not announce a loss.
        assert_eq!(update(r, host, W, 1, actor, 0, 1), 0);
        assert_eq!(host.events.take(), ["find"]);

        for (flags, events) in [
            (NOTIFY_LOSS, &["loss", "find", "fire"][..]),
            (NOTIFY_LOSS | REFRESH, &["loss", "fire"][..]),
        ] {
            r.set_u16(W + FLAGS, flags);
            r.set_u32(W + TARGET, TARGET_KEY);
            r.set_u32(W + TARGET_ID, 7);
            assert_eq!(update(r, host, W, 1, actor, 0, 1), 1);
            assert_eq!(host.events.take(), events);
            assert_eq!(
                (r.u32(W + TARGET), r.u32(W + TARGET_ID)),
                (TARGET_KEY, 0x10007)
            );
        }
    });
}

#[test]
fn lookups_recheck_the_live_generation_and_retention_policy() {
    setup(|r, actor, host| {
        r.set_u32(SOURCE + SCRIPT, EXPR);
        r.set_u8(EXPR, 1);
        r.set_u16(SOURCE + fields::HEALTH, 65535);
        r.set_u16(TARGET_KEY + fields::NUMBER, 0xc026);
        r.set_u32(TARGET_KEY + fields::ID, 7);
        r.set_u8(W + PENDING, 1);
        r.set_u8(W + FIELD, 1);
        assert_eq!(update(r, host, W, 0, actor, 0, 1), 0);
        assert!(host.events.take().is_empty());
        assert_eq!(update(r, host, W, 1, actor, 0, 1), 1);
        assert_eq!(host.events.take(), ["find", "script", "fire"]);
        assert_eq!(r.u32(W + TARGET_ID), 0x10007);
        assert_eq!(update(r, host, W, 1, actor, 0, 1), 1);
        assert_eq!(host.events.take(), ["retain", "fire"]);
        r.set_u16(W + FLAGS, REFRESH);
        assert_eq!(update(r, host, W, 1, actor, 0, 1), 1);
        assert_eq!(host.events.take(), ["retain", "find", "fire"]);
        r.set_u8(W + FIELD, 5);
        assert_eq!(update(r, host, W, 1, actor, 0, 1), 1);
        assert_eq!(host.events.take(), ["retain", "find", "script", "fire"]);
        assert_eq!(r.u32(W + TARGET_ID), 0x30007);
        r.set_u8(W + FIELD, 2);
        assert_eq!(update(r, host, W, 1, actor, 0, 1), 0);
        assert_eq!(host.events.take(), ["retain", "find"]);
        assert_eq!(r.u32(W + TARGET), 0);
        r.set_u8(W + FIELD, 3);
        assert_eq!(update(r, host, W, 1, actor, 0, 1), 1);
        assert_eq!(host.events.take(), ["find", "fire"]);
        for flags in 0..=u8::MAX {
            r.set_u8(W + FLAGS + 1, flags);
            r.set_u32(W + TARGET, TARGET_KEY);
            r.set_u16(W + COUNTDOWN, 0);
            assert!(!acquire(r, host, W, actor, 0));
            assert_eq!(r.u32(W + TARGET) != 0, flags & 64 != 0);
        }
    });
}
