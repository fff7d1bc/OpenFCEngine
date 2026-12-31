use super::*;
use crate::records::fixture;
const POINT: u32 = 0x510100;
const PAIR_ACTOR: u32 = 0x510300;
const CONTACT: u32 = 0x510500;
const FIRST: u32 = 0x510700;
const SECOND: u32 = 0x510900;
const PILOT_A: u32 = 0x510b00;
const PILOT_B: u32 = 0x510d00;
const MATCH: u32 = 0x511100;
const POINTS: u32 = 100;
const CPU: u32 = 0x511300;
const STATS: u32 = 0x511500;

fn scenario(f: impl FnOnce(Records<'_>, Actor, Actor)) {
    fixture(0x510000, 65536, |r| {
        r.set_u32(POINT + PAIR, PAIR_ACTOR);
        r.set_u8(POINT + TEAMS, 7);
        r.set_u8(POINT + TEAMS + 1, 9);
        r.set_u8(CONTACT + TEAM, 7);
        r.set_player(0, FIRST);
        r.set_player(1, SECOND);
        r.set_u32(FIRST + pilots::BLOCK, PILOT_A);
        r.set_u32(SECOND + pilots::BLOCK, PILOT_B);
        r.set_u8(PILOT_B + 193, 1);
        r.set_u32(CAPTAIN, CPU);
        r.set_u32(CPU + STATE, STATS);
        r.set_u32(SESSION, MATCH);
        f(r, Actor::at(POINT).unwrap(), Actor::at(CONTACT).unwrap());
    })
}

#[test]
fn the_proxy_checks_the_owners_full_number_and_fresh_use_edge() {
    scenario(|r, _, contact| {
        r.set_u16(CONTACT + 20, 0xc123);
        r.set_u16(FIRST + 20, 0xc123);
        r.set_u32(CONTACT + 180, SECOND);
        for kind in 0..=u8::MAX {
            r.set_u8(CONTACT + 22, kind);
            let owner = claimant(r, contact).map(Actor::key);
            assert_eq!(
                owner,
                match kind {
                    1 | 5 | 37 => Some(CONTACT),
                    18 => Some(SECOND),
                    _ => None,
                }
            );
        }
        r.set_u8(CONTACT + 22, class::PLAYER_PROXY);
        r.set_u32(CONTACT + 180, 0);
        assert!(claimant(r, contact).is_none());
        r.set_u32(CONTACT + 180, CPU);
        r.set_u16(CPU + 20, 0xc123);
        for number in 0..=u16::MAX {
            r.set_u16(FIRST + 20, number);
            assert_eq!(claimant(r, contact).is_some(), number == 0xc123);
        }
        r.set_u16(FIRST + 20, 0xc123);
        r.set_u32(PILOT_A + 64, 1);
        assert!(claimant(r, contact).is_none());
    });
}

#[test]
fn a_personal_capture_and_a_script_strip_different_number_tags() {
    scenario(|r, point, contact| {
        r.set_u8(CONTACT + 22, class::CAPTAIN);
        r.set_u8(CPU + TEAM, 7);
        r.set_u8(FIRST + TEAM, 7);
        r.set_u32(PLAYER_COUNT, 1);
        r.set_u32(POINT + SCRIPT, STATS + 100);
        r.set_u8(STATS + 100, 1);
        let mut calls = 0;
        for number in 0..=u16::MAX {
            r.set_u16(CPU + 20, number & 0x3fff);
            r.set_u16(CONTACT + 20, number);
            r.set_u8(POINT + SIDE, 0);
            point.set_flags(r, SCRIPT_ENABLED | 1);
            r.set_u32(MATCH + EVENT, 0);
            touch(r, point, contact, |program, script_number| {
                calls += 1;
                assert_eq!(program, STATS + 100);
                assert_eq!(script_number, number & 0x7fff);
                assert_eq!(r.u32(MATCH + EVENT), 6);
                assert_eq!(r.u8(POINT + SIDE), 1);
            });
        }
        assert_eq!(calls, 65536);
        assert_eq!(r.u32(MATCH + POINTS + 4), 65536);
        assert_eq!(r.u32(MATCH + POINTS), 0);
        assert_eq!(r.u16(STATS + 58), 0);
        // Only the entrant is masked when checking for a personal award.
        r.set_u16(CPU + 20, u16::MAX);
        r.set_u32(MATCH + EVENT, 0);
        credit(r, contact, 7);
        assert_eq!(r.u32(MATCH + EVENT), 0);
    });
}

#[test]
fn radius_tests_keep_the_sign_of_the_wrapping_difference() {
    scenario(|r, point, owner| {
        for (height, reach, radius) in [
            (0, 0, 16384),
            (-1024, 23, 23),
            (-1025, 15, -1),
            (32767, 12, 540668),
        ] {
            r.set_u16(POINT + TRIGGER, height as u16);
            r.set_u32(CONTACT + 104, reach);
            r.set_u32(CONTACT + 92, radius as u32);
            assert!(!inside(r, point, owner));
            if radius > 0 {
                r.set_u32(CONTACT + 92, (radius - 1) as u32);
                assert!(inside(r, point, owner));
            }
        }
        r.set_u16(POINT + TRIGGER, (-1024i16) as u16);
        r.set_u32(CONTACT + 104, 0x8000_0000);
        r.set_u32(CONTACT + 92, 0);
        assert!(inside(r, point, owner));
    });
}

#[test]
fn a_proxy_can_resolve_to_a_team_outside_the_admission_pair() {
    scenario(|r, point, contact| {
        r.set_u8(CONTACT + 22, class::PLAYER_PROXY);
        r.set_u32(CONTACT + 180, FIRST);
        r.set_u8(FIRST + TEAM, 255);
        r.set_u8(POINT + UV, 253);
        r.set_u8(POINT + UV + 1, 255);
        r.set_u8(POINT + STEPS, 5);
        r.set_u8(POINT + STEPS + 1, 255);
        touch(r, point, contact, |_, _| panic!());
        assert_eq!(r.u8(POINT + SIDE), 2);
        for actor in [POINT, PAIR_ACTOR] {
            assert_eq!(r.u8(actor + TEAM), 255);
            assert_eq!(r.u8(actor + UV), 7);
            assert_eq!(r.u8(actor + UV + 1), 253);
        }
        assert_eq!(r.u16(PILOT_A + 18), 1);
    });
}

#[test]
fn each_point_award_resolves_the_pilot_and_session_again() {
    scenario(|r, _, _| {
        // The spendable point lands on the player link. The earned point
        // must use the slot stored in the new block one byte farther on.
        let session = FIRST + pilots::BLOCK - 100;
        r.set_u32(SESSION, session);
        r.set_u8(PILOT_A + 1 + pilots::INDEX, 1);
        award_player(r, 0);
        assert_eq!(r.u32(FIRST + pilots::BLOCK), PILOT_A + 1);
        assert_eq!(r.u32(session + 124), 0);
        assert_eq!(r.u32(session + 128), 1);

        // Repeat with the spendable point landing on the session link.
        let session = SESSION - 100;
        r.set_u32(SESSION, session);
        r.set_u32(FIRST + pilots::BLOCK, PILOT_A);
        r.set_u32(session + 124, 0);
        r.set_u32(session + 125, 0);
        award_player(r, 0);
        assert_eq!(r.u32(SESSION), session + 1);
        assert_eq!(r.u32(session + 125), 1);
    });
}

#[test]
fn scoring_rechecks_the_second_slot_and_uses_a_signed_balance_index() {
    scenario(|r, _, owner| {
        r.set_u8(FIRST + TEAM, 7);
        r.set_u8(PILOT_A + 193, 255);
        // The first point increments the second player's team byte.
        r.set_u32(SESSION, SECOND + TEAM - POINTS + 4);
        for (team, credited) in [(6, 1), (7, 0)] {
            r.set_u8(SECOND + TEAM, team);
            r.set_u16(PILOT_B + 18, 0);
            credit(r, owner, 7);
            assert_eq!(r.u8(SECOND + TEAM), team + 1);
            assert_eq!(r.u16(PILOT_B + 18), credited);
        }
        assert_eq!(r.u16(PILOT_A + 18), 2);
    });
}
