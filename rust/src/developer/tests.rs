use super::*;
use crate::{
    actors::fields::{BANDS, CLASS, FLAGS, ID, MAX_HEALTH, NUMBER, TEAM},
    records::fixture_regions,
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
    ]
    .into_iter()
    .enumerate()
    {
        assert_eq!(Command::from_id(i as u32 + 1), Some(c));
        assert_eq!(c as usize, i + 1);
    }
    for id in [0, 11, 99, u32::MAX] {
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
