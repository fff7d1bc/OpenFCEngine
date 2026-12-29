use super::*;
use crate::records::fixture;

const WORLD: u32 = 0x4b0000;
const ENTRY: u32 = 0x4b0100;
const ORDER: u32 = 0x4b0200;
const UNIT: u32 = 0x4b0300;
const CPU: u32 = 0x4b0400;
const STATE: u32 = 0x4b0600;
const FIRST: u32 = 0x4b0800;
const SECOND: u32 = 0x4b0a00;
const BLUE: u32 = 0x4b0c00;
const RED: u32 = 0x4b0e00;

fn setup(r: Records<'_>) {
    r.set_u32(SESSION, WORLD);
    r.set_u32(WORLD + MODE, ASSAULT);
    r.set_u32(ENTRY + DESCRIPTOR, ORDER);
    r.set_u32(ORDER + TEMPLATE, UNIT);
    r.set_u8(UNIT + TEAM, 1);
    r.set_u8(UNIT + KIND, 1);
    r.set_u32(CAPTAIN, CPU);
    r.set_u32(CPU + CAPTAIN_STATE, STATE);
    r.set_player(0, FIRST);
    r.set_player(1, SECOND);
    r.set_u32(FIRST + PROFILE, BLUE);
    r.set_u32(SECOND + PROFILE, RED);
    r.set_u8(FIRST + ACTOR_TEAM, 1);
}

#[test]
fn only_positive_signed_budgets_are_consumed() {
    fixture(0x4a0000, 0x80000, |r| {
        setup(r);
        for left in 0..=u16::MAX {
            r.set_u16(ORDER + REMAINING, left);
            r.set_u16(ORDER + LIVE, u16::MAX);
            r.set_u16(BLUE + 2, u16::MAX);
            request(
                r,
                ENTRY,
                |_| 1,
                |key| {
                    assert_eq!(key, ORDER + REQUEST);
                    let consume = (1..=32767).contains(&left);
                    assert_eq!(r.u16(ORDER + REMAINING), left - u16::from(consume));
                    assert_eq!(r.u16(ORDER + LIVE), 0);
                    assert_eq!(r.u16(BLUE + 2), 0);
                },
            );
        }
    });
}

#[test]
fn reentrant_programs_keep_descriptor_but_refresh_fields() {
    fixture(0x4a0000, 0x80000, |r| {
        setup(r);
        r.set_u32(ORDER + CONDITION, 7);
        request(
            r,
            ENTRY,
            |p| {
                assert_eq!(p, 7);
                0
            },
            |_| panic!(),
        );
        assert_eq!(r.u16(ORDER + LIVE), 0);
        let mut visits = 0;
        request(
            r,
            ENTRY,
            |program| {
                visits += 1;
                match visits {
                    1 => {
                        assert_eq!(program, 7);
                        r.set_u32(ENTRY + DESCRIPTOR, 0);
                        r.set_u16(ORDER + REMAINING, 2);
                        r.set_u32(WORLD + MODE, 2);
                    }
                    2 => assert_eq!(program, 987),
                    _ => panic!(),
                }
                1
            },
            |key| {
                assert_eq!(key, ORDER + REQUEST);
                assert_eq!(r.u16(ORDER + REMAINING), 1);
                assert_eq!(r.u16(ORDER + LIVE), 1);
                assert_eq!(r.u16(BLUE + 2), 0);
                r.set_u32(ORDER + ACTION, 987);
            },
        );
        assert_eq!(visits, 2);
    });
}

#[test]
fn only_the_first_matching_side_receives_creation_credit() {
    fixture(0x4a0000, 0x80000, |r| {
        setup(r);
        let cpu = STATE + CPU_COUNTERS;
        for mask in 0..8 {
            r.set_u8(CPU + ACTOR_TEAM, mask >> 2);
            r.set_u8(FIRST + ACTOR_TEAM, mask & 1);
            r.set_u8(SECOND + ACTOR_TEAM, (mask >> 1) & 1);
            account(r, UNIT, Credit::Created);
            for (field, wins) in [
                (cpu, mask >= 4),
                (BLUE, matches!(mask, 1 | 3)),
                (RED, mask == 2),
            ] {
                assert_eq!(r.u16(field + 2), u16::from(wins));
                r.set_u16(field + 2, 0);
            }
        }
        // Uninspected players can be inaccessible during initialization.
        r.set_player(1, 0x10000);
        r.set_u8(CPU + ACTOR_TEAM, 0);
        account(r, UNIT, Credit::Created);
        assert_eq!(r.u16(BLUE + 2), 1);
        r.set_player(0, 0x10000);
        r.set_u8(CPU + ACTOR_TEAM, 1);
        account(r, UNIT, Credit::Created);
        assert_eq!(r.u16(cpu + 2), 1);
    });
}

#[test]
fn only_four_categories_credit_and_restart_the_strategy_clock() {
    fixture(0x4a0000, 0x80000, |r| {
        setup(r);
        for kind in 0..=u8::MAX {
            r.set_u16(STATE + COUNTDOWN, 27);
            r.set_u8(UNIT + KIND, kind);
            account(r, UNIT, Credit::Created);
            account(r, UNIT, Credit::Released);
            for slot in 0..4 {
                let count = u16::from(kind == slot + 1);
                let base = BLUE + 4 * u32::from(slot);
                assert_eq!(r.u16(base), count);
                assert_eq!(r.u16(base + 2), count);
                r.set_u32(base, 0);
            }
            let valid = (1..=4).contains(&kind);
            assert_eq!(r.u16(STATE + COUNTDOWN), if valid { 0 } else { 27 });
        }
    });
}

#[test]
fn release_infers_the_other_side_and_preserves_targets() {
    fixture(0x4a0000, 0x80000, |r| {
        setup(r);
        r.set_u16(STATE + COUNTDOWN, 53);
        r.set_u32(CPU + 200, FIRST);
        r.set_u32(STATE + 80 + 24, SECOND);
        r.set_u8(UNIT + TEAM, 0);
        account(r, UNIT, Credit::Released);
        assert_eq!(r.u16(STATE + CPU_COUNTERS), 1);
        assert_eq!(r.u16(STATE + COUNTDOWN), 53);
        r.set_u8(UNIT + TEAM, 9);
        account(r, UNIT, Credit::Released);
        assert_eq!(r.u16(BLUE), 1);
        assert_eq!(r.u16(STATE + COUNTDOWN), 0);
        assert_eq!(r.u32(CPU + 200), FIRST);
        assert_eq!(r.u32(STATE + 80 + 24), SECOND);
        r.set_u32(CAPTAIN, 0);
        account(r, UNIT, Credit::Released);
        assert_eq!(r.u16(RED), 1);
        r.set_u8(UNIT + TEAM, 1);
        account(r, UNIT, Credit::Released);
        assert_eq!(r.u16(BLUE), 2);
    });
}

#[test]
fn release_counts_all_matches_and_compares_the_full_template_number() {
    fixture(0x4a0000, 0x80000, |r| {
        setup(r);
        let actor = Actor::at(0x4c0000).unwrap();
        let table = 0x4d0000;
        r.set_u16(actor.key() + 20, u16::MAX);
        r.set_u32(TABLE, table);
        r.set_u32(table, u32::MAX);
        release(r, actor);
        r.set_u32(table, 3);
        r.set_u32(table + 4, ENTRY);
        r.set_u32(table + 8, ENTRY + 64);
        r.set_u32(table + 12, ENTRY);
        r.set_u32(ENTRY + 64 + DESCRIPTOR, ORDER + 64);
        r.set_u32(ORDER + 64 + TEMPLATE, UNIT + 64);
        r.set_u32(UNIT + 64, 0x1ffff);
        r.set_u32(UNIT, 0xffff);
        r.set_u16(BLUE, u16::MAX);
        r.set_u16(ORDER + LIVE, 1);
        release(r, actor);
        assert_eq!(r.u16(ORDER + LIVE), u16::MAX);
        assert_eq!(r.u16(ORDER + 64 + LIVE), 0);
        assert_eq!(r.u16(BLUE), 1);
        r.set_u32(WORLD + MODE, 2);
        release(r, actor);
        assert_eq!(r.u16(ORDER + LIVE), u16::MAX - 2);
        assert_eq!(r.u16(BLUE), 1);
    });
}

mod lifecycle {
    //! Exercise the link from one script instruction through the spawn
    //! queue to retirement. Stand in for only the model and its allocation.
    use super::*;
    use crate::actors::{self, fields, storage};
    use crate::scripts::{self, Recipient};
    use core::cell::Cell;

    const PROGRAM: u32 = 0x4b1000;
    const LIST: u32 = 0x4b1100;
    const BODY: u32 = 0x4b1200;
    const NUMBER: u16 = 9;

    struct World<'a> {
        r: Records<'a>,
        released: Cell<bool>,
    }

    impl scripts::Services for World<'_> {
        fn draw(&self) -> u32 {
            panic!("no random operand")
        }
        fn speech(&self, _: u32, _: Option<u32>, _: bool) -> u32 {
            panic!("no voice")
        }
        fn query(&self, _: u32, _: u32, _: u32) -> u32 {
            panic!("no actor query")
        }
        fn send(&self, to: Recipient, method: u32, value: u32) {
            let Recipient::Spawn(id) = to else {
                panic!("expected spawn point")
            };
            spawns::select(self.r, spawns::Selection::Id(id), method, value, |_| {});
        }
    }

    impl storage::Construction for World<'_> {
        fn handler(&self, _: Records<'_>) -> u32 {
            actors::handler::AIMING
        }
        fn size(&self, _: u32) -> u32 {
            256
        }
        fn initialize(&self, _: u32, actor: Actor) {
            // The reserved unit already counts, even before publication.
            assert_eq!(self.r.u16(ORDER + LIVE), 1);
            assert_eq!(self.r.u16(BLUE + 2), 1);
            assert_eq!(self.r.u32(actors::HEAD), 0);
            self.r
                .set_u16(actor.key() + fields::NUMBER, self.r.u16(UNIT));
            self.r
                .set_u8(actor.key() + ACTOR_TEAM, self.r.u8(UNIT + TEAM));
        }
    }

    impl storage::Pool for World<'_> {
        fn allocate(&self, bytes: u32) -> Actor {
            assert_eq!(bytes, 256);
            Actor::at(BODY).unwrap()
        }
        fn retire(&self, r: Records<'_>, actor: Actor) {
            storage::retire(
                r,
                actor,
                |_, _, _| panic!("no death program"),
                |_| panic!("no voice"),
            )
        }
        fn release(&self, _: u32, actor: Actor) {
            assert!(!self.released.replace(true));
            assert_eq!(self.r.u16(ORDER + LIVE), 0);
            assert_eq!(self.r.u16(BLUE), 1);
            assert_eq!(actors::roster(self.r).next(), Some(actor));
        }
        fn free(&self, actor: Actor) {
            assert!(self.released.get());
            assert_eq!(actor.key(), BODY);
            assert_eq!(self.r.u32(actors::HEAD), 0);
        }
    }

    #[test]
    fn scripted_unit_reserves_one_place_until_the_release_sweep() {
        use storage::Pool;
        fixture(0x4a0000, 0x80000, |r| {
            setup(r);
            let scheduler = r.scheduler;
            let host = World {
                r,
                released: Cell::new(false),
            };
            r.set_u32(TABLE, LIST);
            r.set_u32(LIST, 1);
            r.set_u32(LIST + 4, ENTRY);
            r.set_u32(UNIT, NUMBER.into());
            r.set_u16(ORDER + 14, 1); // one live unit at a time
            r.set_u16(ORDER + 16, 1); // no automatic production
            r.set_u16(ORDER + REMAINING, 2);
            r.set_u16(STATE + COUNTDOWN, 77);
            r.set_u32(ORDER + CONDITION, PROGRAM + 16);
            r.set_u32(ORDER + ACTION, PROGRAM + 32);
            // Select point 9, request command 71 with a zero payload.
            for (i, byte) in [0x89, 0xc7, 0x80, 0x3c, 0].into_iter().enumerate() {
                r.set_u8(PROGRAM + i as u32, byte);
            }
            let run = |program| scripts::run(r, &host, program, 0, u32::MAX, 0);
            run(PROGRAM);
            assert_eq!(r.u16(ORDER + LIVE), 0);
            assert_eq!(r.u16(BLUE + 2), 0);
            spawns::end_turn(r, 8, run, |request| {
                assert_eq!(request, ORDER + REQUEST);
                scheduler.order(r, &host, &host);
            });
            let unit = actors::roster(r).next().unwrap();
            assert_eq!(unit.number(r), NUMBER);
            assert_eq!(r.u16(ORDER + REMAINING), 1);
            assert_eq!(r.u16(STATE + COUNTDOWN), 77);
            host.retire(r, unit);
            assert_eq!(unit.id(r), 0);
            assert_eq!(r.u16(ORDER + LIVE), 1);
            run(PROGRAM); // still full
            scheduler.sweep(r, &host);
            assert!(host.released.get());
            assert_eq!(r.u16(STATE + COUNTDOWN), 0);
            spawns::end_turn(r, 8, run, |_| panic!("capacity was full at selection"));
            assert_eq!(r.u16(ORDER + REMAINING), 1);
            assert_eq!((r.u16(BLUE), r.u16(BLUE + 2)), (1, 1));
            assert_eq!(r.u32(STATE + CPU_COUNTERS), 0);
        });
    }
}
