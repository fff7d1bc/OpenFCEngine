use super::*;
use crate::{
    actors::{HEAD, SESSION, class, fields},
    flight::{CAPTAIN_ACTOR, STATE},
    mission::assault::{Account, Force},
    records::fixture,
};

const A: u32 = 0x10000;
const STATE_KEY: u32 = 0x11000;
const MISSION: u32 = 0x12000;
const P: u32 = 0x13000;
const T: u32 = 0x14000;
const D: u32 = 0x15000;

pub(super) fn captain(f: impl FnOnce(Aircraft<'_>)) {
    fixture(A, 0x520000 - A as usize, |r| {
        r.set_u32(SESSION, MISSION);
        r.set_u32(CAPTAIN_ACTOR, A);
        r.set_u32(A + STATE, STATE_KEY);
        r.set_u8(A + 24, 2);
        r.set_u8(STATE_KEY + OTHER_TEAM, 1);
        r.set_u32(MISSION + LEVEL, 9);
        r.set_player(0, P);
        for (actor, kind) in [(P, 1), (T, 5), (D, 28)] {
            r.set_u32(actor + 8, actor + 42);
            r.set_u8(actor + 22, kind);
            r.set_u8(actor + 24, 1);
        }
        r.set_u32(P + pilots::BLOCK, P + 512);
        f(Aircraft {
            r,
            actor: Actor::at(A).unwrap(),
        });
    });
}

#[test]
fn three_controllers_keep_the_old_generation_until_the_slot_changes() {
    captain(|plane| {
        let r = plane.r;
        let target = Actor::at(T).unwrap();
        plane.follow(target);
        plane.fire_at(target);
        r.set_u32(T + 8, 0x80000007);
        r.set_u8(A + MOVEMENT, RETURNING);
        plane.follow(target);
        plane.fire_at(target);
        assert_eq!(r.u8(A + MOVEMENT), NORMAL);
        assert_eq!(r.u32(A + SAVED_ID), T + 42);
        r.set_u16(A + CADENCE + cadence::PERIOD, 65535);
        plane.resume_aim();
        for weapon in [A + CADENCE, STATE_KEY + FIRST_GUN, STATE_KEY + SECOND_GUN] {
            assert_eq!(r.u32(weapon + cadence::TARGET), T);
            assert_eq!(r.u32(weapon + cadence::TARGET_ID), T + 42);
            assert_eq!(r.u16(weapon + cadence::COUNTDOWN), 65535);
            assert_eq!(r.u8(weapon + cadence::FIELD), 4);
            assert_eq!(r.u16(weapon + cadence::VALUE), 1);
        }
        r.set_u16(A + CADENCE + cadence::PERIOD, 16);
        r.set_u8(STATE_KEY + OTHER_TEAM, 7);
        plane.resume_aim();
        assert_eq!(r.u16(A + CADENCE + cadence::COUNTDOWN), 16);
        assert_eq!(r.u16(A + CADENCE + cadence::VALUE), 1);
    });
}

#[test]
fn ordered_scan_rechecks_the_roster_after_each_neutral_draw() {
    captain(|plane| {
        let r = plane.r;
        for key in [T, D] {
            r.set_u8(key + fields::CLASS, class::CAPTURE);
            r.set_u8(key + fields::TEAM, 0);
        }
        r.set_u32(HEAD, T);
        r.set_u32(T + POSITION, 0x90000);
        r.set_u32(D + POSITION, 0x90001);
        r.set_u32(MISSION + Account::Funds.offset(1), 3);
        let draws = core::cell::Cell::new(0);
        plane.decide(|| {
            draws.set(draws.get() + 1);
            match draws.get() {
                1 => {
                    r.set_u32(T, D);
                    r.set_u8(STATE_KEY + MODE, ESCORT);
                    0
                }
                2 => 2,
                3 => 1,
                _ => panic!("unexpected draw"),
            }
        });
        // Escort saw no friend and returned to patrol. D became the
        // fallback after jitter raised the score of the closer T.
        assert_eq!(plane.mode(), PATROL);
        assert_eq!(plane.course(), Actor::at(D));
        assert_eq!(plane.aim(), None);
        // Patrol's air order consumes the next draw from the same stream.
        assert_eq!(draws.get(), 3);
        assert_eq!(plane.field(Force::Air.home_queue()), 2);
        assert_eq!(plane.field(Account::Funds.offset(1)), 1);
    });
}

#[test]
fn a_tied_neutral_post_raises_the_incumbents_score_for_the_next_challenge() {
    captain(|plane| {
        let r = plane.r;
        let mut scan = Survey::default();
        for (actor, distance, draw, winner, score) in [
            (T, 100, 7, T, 100),
            (D, 104, 4, T, 104),
            (P, 105, 2, P, 105),
        ] {
            r.set_u8(actor + fields::CLASS, class::CAPTURE);
            r.set_u8(actor + fields::TEAM, 0);
            r.set_u32(actor + POSITION, distance);
            scan.inspect(plane, Actor::at(actor).unwrap(), &|| draw);
            let best = scan[NeutralPost].unwrap();
            assert_eq!((best.actor.key(), best.score), (winner, score));
        }
    });
}

#[test]
fn only_friendly_turrets_strictly_inside_the_radius_count_toward_home_defense() {
    captain(|plane| {
        let r = plane.r;
        r.set_u8(T + fields::CLASS, class::TURRET);
        r.set_u32(STATE_KEY + HOME, 0x300000);
        for (team, position, count) in [(2, 0x100000, 0), (1, 0x100001, 0), (2, 0x100001, 1)] {
            r.set_u8(T + fields::TEAM, team);
            r.set_u32(T + POSITION, position);
            let mut scan = Survey::default();
            scan.inspect(plane, Actor::at(T).unwrap(), &|| panic!());
            assert_eq!(scan.home_turrets, count);
            assert!(scan.pursuit(r).is_none());
        }
    });
}

#[test]
fn defense_ties_favor_dreadnoughts_and_reach_is_strict() {
    captain(|plane| {
        let r = plane.r;
        r.set_u32(HEAD, T);
        r.set_u32(T, D);
        r.set_u32(T + POSITION, 0x10000);
        r.set_u32(D + POSITION, 0x10000);
        r.set_u16(A + CADENCE + cadence::RANGE, 0x1000);
        plane.decide(|| 0);
        assert_eq!(plane.mode(), DEFEND);
        assert_eq!(plane.course(), Actor::at(D));
        assert_eq!(plane.aim(), None);
        r.set_u16(A + CADENCE + cadence::RANGE, 0x1001);
        plane.decide(|| 0);
        assert_eq!(plane.aim(), Actor::at(D));
    });
}

#[test]
fn escort_counts_each_improvement_but_not_ties_and_excludes_the_edge() {
    captain(|plane| {
        let r = plane.r;
        r.set_u8(T + 24, 2);
        r.set_u8(D + 24, 2);
        let mut scan = Survey::default();
        for distance in [0x68001, 0x68000, 0x68000] {
            r.set_u32(T + POSITION, distance);
            scan.inspect(plane, Actor::at(T).unwrap(), &|| panic!());
        }
        assert_eq!(scan.escort_weight, 1);
        r.set_u32(D + POSITION, 0x78000);
        scan.inspect(plane, Actor::at(D).unwrap(), &|| panic!());
        assert_eq!(scan.escort_weight, 11);
        plane.escort(&scan);
        assert_eq!(plane.mode(), PATROL);
        r.set_u32(T + POSITION, 0x67fff);
        scan.inspect(plane, Actor::at(T).unwrap(), &|| panic!());
        plane.escort(&scan);
        assert_eq!(plane.mode(), ESCORT);
        assert_eq!(plane.course(), Actor::at(T));
    });
}

#[test]
fn a_protected_player_is_skipped_and_a_quarter_is_too_healthy() {
    captain(|plane| {
        let r = plane.r;
        let player = Actor::at(P).unwrap();
        r.set_u16(P + fields::MAX_HEALTH, 101);
        r.set_u16(P + fields::HEALTH, 24);
        let mut scan = Survey::default();
        for (blink, shield) in [(0, 1), (1, 0)] {
            r.set_u16(P + 512 + pilots::BLINK, blink);
            r.set_u16(P + 512 + pilots::SHIELD, shield);
            scan.inspect(plane, player, &|| panic!());
            assert!(scan[Player].is_none());
        }
        r.set_u16(P + 512 + pilots::BLINK, 0xffff);
        scan.inspect(plane, player, &|| panic!());
        assert_eq!(scan.pursuit(r).unwrap().0, Player);
        r.set_u16(P + fields::HEALTH, 25);
        assert!(scan.pursuit(r).is_none());
        assert!(scan.keep_aim(Some(player)));
    });
}

#[test]
fn patrol_priority() {
    captain(|plane| {
        let r = plane.r;
        r.set_u16(P + 30, 100);
        for (actor, score) in [(P, 40), (D, 40), (T, 1)] {
            r.set_u32(actor + POSITION, score);
        }
        for (health, score, expected) in [
            (25, 40, EnemyDreadnought),
            (24, 40, Player),
            (24, 0x50000, EnemyDreadnought),
        ] {
            r.set_u16(P + 28, health);
            r.set_u32(P + POSITION, score);
            let mut scan = Survey::default();
            for key in [T, D, P] {
                scan.inspect(plane, Actor::at(key).unwrap(), &|| panic!());
            }
            assert_eq!(scan.pursuit(r).unwrap().0, expected);
        }
    });
}

#[test]
fn turret_priority() {
    captain(|plane| {
        let r = plane.r;
        r.set_u8(T + 22, 36);
        r.set_u8(D + 22, 36);
        r.set_u8(T + 24, 0);
        for (neutral, enemy, expected) in [
            (0x60000, 0x50000, NeutralPost),
            (0x60000, 0x4ffff, EnemyPost),
            (0x5ffff, 0x4ffff, NeutralPost),
        ] {
            r.set_u32(T + POSITION, neutral);
            r.set_u32(D + POSITION, enemy);
            let mut scan = Survey::default();
            for key in [D, T] {
                scan.inspect(plane, Actor::at(key).unwrap(), &|| 0);
            }
            assert_eq!(scan.pursuit(r).unwrap().0, expected);
        }
    });
}

// Preserve the current classification. Asking which damage effect to draw
// is a different question from classifying an aircraft for pursuit.
#[test]
fn survey_aircraft_observes_the_whole_byte() {
    captain(|plane| {
        let r = plane.r;
        let other = Actor::at(T).unwrap();
        r.set_u8(T + crate::actors::fields::CLASS, 9);
        for (byte, expected) in [
            (2, LightAircraft),
            (10, HeavyAircraft),
            (0x12, HeavyAircraft),
        ] {
            r.set_u8(T + crate::actors::fields::DAMAGE_KIND, byte);
            let mut scan = Survey::default();
            scan.inspect(plane, other, &|| panic!("unexpected random draw"));
            assert!(
                scan[expected].is_some(),
                "byte={byte:#x} expected {expected:?}"
            );
        }
    });
}
