use super::*;
use crate::{
    actors::fields::{BANDS, CLASS, FLAGS, ID, MAX_HEALTH, NUMBER, TEAM},
    menu::VISIT_PLAYERS,
    mission::assault::{Account, Force},
    records::fixture_regions,
    schedule::opening::fixture as opening,
};
use Command::*;
const PILOT: u32 = 0x10001000;
const DATA: u32 = 0x10002000;
const PROXY_KEY: u32 = 0x10003000;
const WORLD: u32 = 0x10004000;
const TANK: u32 = 0x10005000;
const TABLE: u32 = 0x4c9678;

fn fixture(f: impl FnOnce(Records<'_>, &mut Tools)) {
    fixture_regions([(0x480000, 0xb0000), (0x10000000, 0x10000)], |r| {
        r.set_player(0, PILOT);
        r.set_u32(SESSION, WORLD);
        r.set_u32(PHASE, PLAY);
        r.set_u32(WORLD + SESSION_MODE, ASSAULT);
        for (actor, kind) in [(PILOT, 1), (PROXY_KEY, 18), (TANK, 5)] {
            r.set_u32(actor + ID, 7);
            r.set_u8(actor + CLASS, kind);
            r.set_u8(actor + TEAM, 1);
            r.set_u16(actor + HEALTH, 20);
        }
        r.set_u16(PILOT + MAX_HEALTH, 300);
        r.set_u32(PILOT + BLOCK, DATA);
        r.set_u32(PILOT + PROXY, PROXY_KEY);
        r.set_u32(PROXY_KEY + OWNER, PILOT);
        for (i, key) in [5, 19, 34].into_iter().enumerate() {
            let i = i as u32;
            r.set_u8(DATA + 144 + i, key);
            let def = TABLE + 84 * i;
            r.set_u8(def, key);
            r.set_u16(def + 8, 100 + i as u16);
            r.set_u16(def + 40, 20 + i as u16);
            r.set_u32(def + 68, 1 + i);
            r.set_u32(def + 80, 7 + i);
        }
        r.set_u32(ammo::COUNT, 3);
        f(r, &mut Tools::new());
    });
}

#[test]
fn live_grants_wait_for_the_real_opener_while_old_tapes_remain_immediate() {
    for recorded in [true, false] {
        fixture(|r, tools| {
            r.set_u32(WORLD + VISIT_PLAYERS, 1);
            opening::install(r, 10, 23);
            assault::prepare(r);
            let id = if recorded { 5 } else { live_id(r, 5) };
            assert_eq!(id, if recorded { 5 } else { 11 });
            assert_eq!(live_id(r, 6), 6); // Sky Captain's funds are already final.
            for n in 1..=6 {
                let change = tools.apply(r, Command::from_id(id).unwrap()).unwrap();
                if !recorded {
                    let Change::Queued { side, amount } = change else {
                        panic!()
                    };
                    assert_eq!((side, amount), (0, n * 100));
                }
            }
            let prior = if recorded { 600 } else { 0 };
            let funds = WORLD + Account::Funds.offset(0);
            assert_eq!(r.u32(funds), prior);
            r.set_u32(opening::GATE, 10);
            opening::step(r, 14); // Different row, no grant.
            opening::step(r, 1); // Predicate failed.
            assert_eq!(r.u32(funds), prior);
            assert_eq!(assault::checkpoint(r), [2, 600 - prior, 0]);
            r.set_u32(opening::GATE, 0);
            opening::step(r, 15);
            assert_eq!(r.u32(funds), if recorded { 10 } else { 610 });
            assert_eq!(r.u32(WORLD + Account::Earned.offset(0)), 0);
            assert_eq!(assault::checkpoint(r), [0; 3]);
            assert_eq!(live_id(r, 5), 5);
            assert!(tools.apply(r, OpeningPoints).is_none());
            assert!(tools.apply(r, Points).is_some());
            opening::step(r, 1000);
            assert_eq!(r.u32(funds), if recorded { 110 } else { 710 });
        });
    }
}

#[test]
fn both_seats_and_captain_receive_exact_opening_balances_without_modifying_forces() {
    for players in [1, 2] {
        fixture(|r, tools| {
            r.set_u32(WORLD + VISIT_PLAYERS, players);
            let reserved = WORLD + Force::Ground.reserved(1);
            r.set_u32(reserved, 7);
            opening::install(r, 21, 12);
            assault::prepare(r);
            let id = live_id(r, 6);
            assert_eq!(id == 12, players == 2);
            assert!(tools.apply(r, Command::from_id(id).unwrap()).is_some());
            opening::step(r, 15);
            let red = r.u32(WORLD + Account::Funds.offset(0));
            let blue = r.u32(WORLD + Account::Funds.offset(1));
            assert_eq!(red, 21);
            assert_eq!(blue, if players == 2 { 112 } else { 100 });
            assert_eq!(r.u32(reserved), 7);
            assert_eq!(r.u32(WORLD + Account::Earned.offset(1)), 0);
            assert_eq!(live_id(r, 6), 6);
        });
    }
}

#[test]
fn a_new_visit_drops_any_undelivered_grants() {
    fixture(|r, tools| {
        opening::install(r, 10, 23);
        assault::prepare(r);
        assert!(tools.apply(r, OpeningPoints).is_some());
        assert_eq!(assault::checkpoint(r), [2, 100, 0]);
        assault::prepare(r);
        assert_eq!(assault::checkpoint(r), [2, 0, 0]);
        opening::step(r, 15);
        assert_eq!(r.u32(WORLD + Account::Funds.offset(0)), 10);
    });
}

#[test]
fn command_ids_and_local_actor_guards() {
    for (i, c) in [
        Protect,
        Heal,
        Ammo,
        Unlimited,
        Points,
        EnemyPoints,
        Friendly,
        Enemy,
        Clear,
        Boost,
        OpeningPoints,
        OpeningEnemyPoints,
    ]
    .into_iter()
    .enumerate()
    {
        assert_eq!(Command::from_id(i as u32 + 1), Some(c));
        assert_eq!(c as usize, i + 1);
    }
    for id in [0, 13, 99, u32::MAX] {
        assert_eq!(Command::from_id(id), None);
    }
    fixture(|r, t| {
        for bad in [0, 0x10001001, 0x7ffffffc] {
            r.set_player(0, bad);
            assert!(t.apply(r, Heal).is_none());
            assert!(boost_counts(r).is_none());
        }
        r.set_player(0, PILOT);
        for (at, bad) in [
            (PHASE, 0),
            (SESSION, 4),
            (PILOT + ID, 0x80000007),
            (PILOT + BLOCK, 3),
            (PILOT + PROXY, 0),
            (PROXY_KEY + OWNER, 0),
            (PROXY_KEY + ID, 0),
        ] {
            let original = r.u32(at);
            r.set_u32(at, bad);
            assert!(t.apply(r, Heal).is_none());
            assert!(boost_counts(r).is_none());
            r.set_u32(at, original);
        }
        for (at, bad) in [
            (MODE, 2),
            (PILOT + CLASS, 18),
            (PROXY_KEY + CLASS, 1),
            (DATA + INDEX, 1),
        ] {
            let original = r.u8(at);
            r.set_u8(at, bad);
            assert!(t.apply(r, Ammo).is_none());
            r.set_u8(at, original);
        }
        for (at, bad) in [
            (DATA + RESPAWN, 1),
            (PILOT + HEALTH, 65535),
            (PILOT + MAX_HEALTH, 0),
            (PROXY_KEY + HEALTH, 65535),
        ] {
            let original = r.u16(at);
            r.set_u16(at, bad);
            assert!(t.apply(r, Ammo).is_none());
            r.set_u16(at, original);
        }
        r.set_u32(PHASE, PAUSE);
        r.set_u8(PILOT + BANDS, 1);
        r.set_u32(PILOT + FLAGS, 0);
        let Some(Change::Health {
            actor,
            previous,
            block,
            amount,
        }) = t.apply(r, Heal)
        else {
            panic!()
        };
        assert_eq!(
            (actor.key(), previous, block, amount),
            (PILOT, 20, DATA, 300)
        );
        assert_eq!(r.u16(PILOT + HEALTH), 300);
        assert_eq!(r.u16(PROXY_KEY + HEALTH), 300);
        assert!(t.apply(r, Protect).is_some());
        assert!(!t.protected(r, actor, Recipient::Player));
        r.set_u32(PHASE, PLAY);
        assert!(t.protected(r, actor, Recipient::Player));
        assert!(!t.protected(r, Actor::at(PROXY_KEY).unwrap(), Recipient::Player));
        let Some(Change::Reset(flags)) = t.apply(r, Clear) else {
            panic!()
        };
        assert_eq!(flags, 2);
        assert!(!t.protected(r, actor, Recipient::Player));
    });
}

#[test]
fn grants_preflight_all_three_definitions_and_share_real_pickup_rules() {
    fixture(|r, t| {
        assert_eq!(boost_counts(r), Some([0; 3]));
        for i in 0..3 {
            let id = TABLE + 84 * i;
            let old = r.u8(id);
            r.set_u8(id, 77);
            assert!(t.apply(r, Boost).is_none());
            assert!(t.apply(r, Unlimited).is_none());
            assert!(!t.on(Unlimited));
            assert_eq!(r.u32(TABLE + 68), 1);
            assert_eq!(r.u16(DATA + 132), 0);
            r.set_u8(id, old);
        }
        let last = TABLE + 2 * 84 + 40;
        for (base, option) in [(0, 0), (0xffff, 0), (0, 3), (26215, 1), (21846, 2)] {
            r.set_u16(last, base);
            r.set_u32(WORLD + 8, option);
            assert!(t.apply(r, Boost).is_none());
            assert_eq!(boost_counts(r), Some([0; 3]));
        }
        r.set_u16(last, 21845);
        let Some(Change::Boost(counts)) = t.apply(r, Boost) else {
            panic!()
        };
        assert_eq!(counts, [30, 31, 32767]);
        assert_eq!(r.u32(TABLE + 68), 7);
        assert_eq!(r.u32(TABLE + 80), 1);
        assert!(t.apply(r, Boost).is_some());
        assert_eq!(r.u32(TABLE + 68), 7);
        r.set_u32(WORLD + 8, 0);
        assert!(t.apply(r, Unlimited).is_some());
        assert_eq!(r.u16(DATA + 132), 100);
        r.set_u16(DATA + 132, 0);
        r.set_u16(DATA + RESPAWN, 10);
        assert!(t.update(r) && t.on(Unlimited));
        assert_eq!(r.u16(DATA + 132), 0);
        r.set_u16(DATA + RESPAWN, 0);
        assert!(t.update(r));
        assert_eq!(r.u16(DATA + 132), 100);
        r.set_u32(ammo::COUNT, 2);
        assert!(!t.update(r));
        assert!(!t.on(Unlimited));
    });
}

#[test]
fn points_and_both_tank_sides_keep_team_over_a_respawn() {
    fixture(|r, t| {
        r.set_u32(WORLD + 100, 9950);
        let Some(Change::Score {
            side,
            before,
            after,
        }) = t.apply(r, Points)
        else {
            panic!()
        };
        assert_eq!((side, before, after), (0, 9950, 9999));
        assert!(t.apply(r, Points).is_none());
        r.set_u32(WORLD + 100, u32::MAX);
        assert!(t.apply(r, Points).is_none());
        assert!(t.apply(r, EnemyPoints).is_some());
        assert_eq!(r.u32(WORLD + 104), 100);
        let tank = Actor::at(TANK).unwrap();
        assert!(t.apply(r, Friendly).is_some());
        r.set_u16(TANK + NUMBER, 75);
        assert!(t.protected(r, tank, Recipient::Ordinary));
        r.set_u8(TANK + TEAM, 2);
        r.set_u16(TANK + NUMBER, 204);
        assert!(!t.protected(r, tank, Recipient::Ordinary));
        assert!(t.apply(r, Enemy).is_some());
        r.set_u32(PILOT + ID, 0x80000007);
        for (team, templates) in [(1, [75, 173, 87, 205, 144]), (2, [77, 204, 154, 172, 185])] {
            r.set_u8(TANK + TEAM, team);
            for template in templates {
                r.set_u16(TANK + NUMBER, 0x8000 | template);
                assert!(t.protected(r, tank, Recipient::Ordinary));
            }
            r.set_u16(TANK + NUMBER, 71);
            assert!(!t.protected(r, tank, Recipient::Ordinary));
        }
        r.set_u32(PILOT + ID, 7);
        r.set_u16(TANK + NUMBER, 204);
        for key in [MODE, PROGRESS] {
            r.set_u8(key, 6);
            assert!(t.apply(r, Points).is_none());
            assert!(!t.protected(r, tank, Recipient::Ordinary));
            r.set_u8(key, 0);
        }
        r.set_u8(MODE, 1);
        assert!(t.apply(r, Ammo).is_some());
        assert!(t.apply(r, Friendly).is_none());
        t.reset();
        assert!(!t.protected(r, tank, Recipient::Ordinary));
    });
}

#[test]
fn a_dormant_timer_cannot_strand_grants_or_clear_a_custom_balance() {
    fixture(|r, _| {
        opening::install(r, 10, 10);
        r.set_u32(opening::GATE, (-10i32) as u32);
        let key = WORLD + Account::Funds.offset(0);
        r.set_u32(key, 35);
        assault::prepare(r);
        assert_eq!(live_id(r, 5), 5);
        assert_eq!(r.u32(key), 35);
    })
}

#[test]
fn a_later_scripted_reset_is_not_an_opening_deposit() {
    fixture(|r, tools| {
        opening::install(r, 10, 10);
        // Frequent polling of a one-minute timer still means a late reset.
        r.set_u32(opening::GATE, 18_000);
        assault::prepare(r);
        assert_eq!(live_id(r, 5), 5);
        assert!(tools.apply(r, Points).is_some());
        assert_eq!(r.u32(WORLD + Account::Funds.offset(0)), 100);
        assert_eq!(assault::checkpoint(r), [0; 3]);
    });
}
