use super::{
    search::{self, Query},
    *,
};
use crate::actors::{
    fields,
    pilots::{TARGET, TARGET_ID},
};
use crate::records::fixture;

const BASE: u32 = 0x500000;
const DATA: u32 = BASE + 0x800;
const TEAM_ONE: Query = Query {
    field: 4,
    value: 1,
    mode: 0,
    range: 0x18000,
    cutoff: 0xffff0000,
    prefer_priority: 0,
};

fn scene(test: impl FnOnce(Records<'_>, Actor, [Actor; 3])) {
    fixture(BASE, 0x10000, |r| {
        let source = Actor::at(BASE + 0x100).unwrap();
        r.set_u32(source.key() + fields::ID, 1);
        r.set_u8(source.key() + fields::CLASS, PLAYER);
        r.set_u32(source.key() + PLAYER_DATA, DATA);
        r.set_u32(source.key() + PLAYER_AIM, 65536);
        let targets = [0, 1, 2].map(|i| {
            let key = BASE + 0x200 + i * 0x100;
            r.active().set(i, Actor::at(key));
            r.set_u32(key + fields::ID, 2 + i);
            r.set_u8(key + TEAM, 1);
            r.set_u32(key + X, 65536);
            r.set_u32(key + fields::CENTER, 3 + i);
            Actor::at(key).unwrap()
        });
        r.active().set_count(3);
        test(r, source, targets);
    });
}

fn no_draw() -> u32 {
    panic!("unexpected draw")
}
fn no_ray(_: [i32; 3], _: [i32; 3]) -> bool {
    panic!("unexpected ray")
}

#[test]
fn signed_distance_uses_player_aim_and_truncates_negative_projection() {
    scene(|r, source, [a, ..]| {
        assert_eq!(Cone::new(65536, 0).distance(r, source, a), None);
        assert_eq!(PICK.distance(r, source, a), Some(65536));
        r.set_u8(source.key() + fields::CLASS, 3);
        assert_eq!(PICK.distance(r, source, a), None);
        r.set_u32(source.key() + BODY_FORWARD, (-50001_i32) as u32);
        r.set_u32(a.key() + X, 500);
        r.set_u32(a.key() + Z, 800);
        let probe = |cutoff| Cone::new(887, cutoff).distance(r, source, a);
        assert_eq!(probe((-28255_i32) as u32), Some(886));
        assert_eq!(probe((-28254_i32) as u32), None);
        r.set_u32(a.key() + X, 255);
        r.set_u32(a.key() + Z, 0);
        assert_eq!(probe(i32::MAX as u32), Some(0));
    });
}

#[test]
fn only_positive_cooldowns_advance_and_wrap_before_clamping() {
    assert_eq!(cooldown(0, 5), None);
    assert_eq!(cooldown(u32::MAX, 1), None);
    assert_eq!(cooldown(9, 9), Some(0));
    assert_eq!(cooldown(9, 10), Some(0));
    assert_eq!(cooldown(9, u32::MAX), Some(10));
    assert_eq!(cooldown(9, 0x8000_0000), Some(0));
}

#[test]
fn manual_miss_remembers_the_slot_until_automatic_success() {
    scene(|r, source, [a, b, ..]| {
        r.active().set_count(1);
        acquire(r, source, true);
        acquire(r, source, false);
        assert_eq!(r.u32(DATA + TARGET), a.key());
        assert_eq!(r.u32(DATA + EXCLUDE), a.key());
        acquire(r, source, true);
        assert_eq!(r.u32(DATA + EXCLUDE), a.key());
        r.active().set_count(2);
        acquire(r, source, true);
        assert_eq!(r.u32(DATA + TARGET), b.key());
        assert_eq!(r.u32(DATA + TARGET_ID), b.id(r));
        assert_eq!(r.u32(DATA + EXCLUDE), 0);
        // Losing a retained lock does not run another acquisition.
        r.set_u32(DATA + EXCLUDE, a.key());
        r.set_u32(b.key() + fields::ID, 999);
        tick(r, source, 8);
        assert_eq!(r.u32(DATA + TARGET), 0);
        assert_eq!(r.u32(DATA + TARGET_ID), 3);
        assert_eq!(r.u32(DATA + EXCLUDE), a.key());
        acquire(r, source, true);
        assert_eq!(r.u32(DATA + TARGET), a.key());
    });
}

#[test]
fn cycling_needs_only_the_key_and_lost_flags_precede_the_identity_check() {
    scene(|r, source, _| {
        r.active().set_count(0);
        // The flags start the mapped page. Reading this actor's ID would fail.
        let target = Actor::at(BASE - fields::FLAGS).unwrap();
        assert!(!r.readable(target.key() + fields::ID, 4));
        target.set_flags(r, LOST);
        r.set_u32(DATA + TARGET, target.key());
        r.set_u32(DATA + TARGET_ID, 0x10011);
        acquire(r, source, false);
        assert_eq!(r.u32(DATA + TARGET), target.key());
        assert_eq!(r.u32(DATA + EXCLUDE), target.key());
        tick(r, source, 8);
        assert_eq!(r.u32(DATA + TARGET), 0);
        assert_eq!(r.u32(DATA + TARGET_ID), 0x10011);
        assert_eq!(r.u32(DATA + EXCLUDE), target.key());
    });
}

#[test]
fn retention_only_rejects_two_flag_bits_and_never_measures_a_recycled_slot() {
    scene(|r, source, [a, ..]| {
        r.active().set_count(1);
        r.set_u32(DATA + TARGET_ID, a.id(r));
        for bit in 0..32 {
            a.set_flags(r, 1 << bit);
            r.set_u32(DATA + TARGET, a.key());
            tick(r, source, 0);
            assert_eq!(r.u32(DATA + TARGET) == 0, matches!(bit, 0 | 17));
            assert_eq!(
                nearest(r, source, None, PICK).is_none(),
                matches!(bit, 0 | 2 | 17)
            );
        }
        let stale = BASE + 0x10000 - 40; // Flags and ID fit, position does not.
        r.set_u32(DATA + TARGET, stale);
        tick(r, source, 0);
        assert_eq!(r.u32(DATA + TARGET), 0);
    });
}

#[test]
fn search_excludes_nonpositive_and_duplicate_ids_and_reads_full_operands() {
    scene(|r, source, [a, b, c]| {
        let find = |q| search::find(r, source, q, no_draw, no_ray);
        for count in [0, u32::MAX, 0x80000000] {
            r.active().set_count(count);
            assert_eq!(find(TEAM_ONE), None);
            assert_eq!(
                find(Query {
                    mode: 6,
                    ..TEAM_ONE
                }),
                Some(source)
            );
        }
        r.active().set_count(3);
        r.set_u32(a.key() + fields::ID, 0);
        r.set_u32(b.key() + fields::ID, u32::MAX);
        r.set_u32(c.key() + fields::ID, 1);
        assert_eq!(find(TEAM_ONE), None);
        r.set_u32(c.key() + fields::ID, 0x7fff_ffff);
        r.set_u16(c.key() + fields::NUMBER, 0x4001);
        r.set_u8(c.key() + fields::CLASS, 3);
        r.set_u8(c.key() + fields::GROUP, 6);
        for (field, value) in [(1, 3), (2, 0x4001), (3, 6), (4, 1), (7, 0)] {
            assert_eq!(
                find(Query {
                    field,
                    value,
                    ..TEAM_ONE
                }),
                Some(c)
            );
        }
        assert_eq!(
            find(Query {
                field: 2,
                value: 0x14001,
                ..TEAM_ONE
            }),
            None
        );
        for team in 0..=u8::MAX {
            r.set_u8(c.key() + TEAM, team);
            let mask = 1u32 << (team % 32);
            assert_eq!(
                find(Query {
                    field: 5,
                    value: mask,
                    ..TEAM_ONE
                }),
                Some(c)
            );
            assert_eq!(
                find(Query {
                    field: 5,
                    value: !mask,
                    ..TEAM_ONE
                }),
                None
            );
        }
    });
}

#[test]
fn random_rescans_after_one_draw_without_access_filters() {
    scene(|r, source, [a, b, c]| {
        let random = Query {
            mode: 2,
            ..TEAM_ONE
        };
        a.set_flags(r, 1);
        b.set_flags(r, 0x20000);
        c.set_flags(r, 1);
        assert_eq!(search::find(r, source, random, no_draw, no_ray), None);
        c.set_flags(r, 0);
        // One eligible actor. Ordinal zero belongs to the blocked first slot.
        assert_eq!(search::find(r, source, random, || 5, no_ray), Some(a));
        r.set_u8(source.key() + fields::CLASS, 4);
        assert_eq!(search::find(r, source, random, || 5, no_ray), Some(b));
        let shortened = search::find(
            r,
            source,
            random,
            || {
                r.active().set_count(1);
                1
            },
            no_ray,
        );
        assert_eq!(shortened, None);
        a.set_flags(r, 0);
        let replaced = search::find(
            r,
            source,
            random,
            || {
                r.active().set(0, Some(c));
                0
            },
            no_ray,
        );
        assert_eq!(replaced, Some(c));
    });
}

#[test]
fn visibility_follows_priority_then_distance_and_uses_the_bound_center() {
    scene(|r, source, [a, b, c]| {
        let query = Query {
            mode: 3,
            prefer_priority: 1,
            ..TEAM_ONE
        };
        r.set_u32(source.key() + fields::CENTER, 2);
        r.set_u8(a.key() + fields::DAMAGE_KIND, 0xf1);
        r.set_u8(b.key() + fields::DAMAGE_KIND, 0x21);
        r.set_u8(c.key() + fields::DAMAGE_KIND, 2);
        r.set_u32(c.key() + X, 80000);
        r.active().set_count(1);
        let mut rays = Vec::new();
        let winner = search::find(r, source, query, no_draw, |start, end| {
            assert_eq!(start, [2, 0, 0]);
            rays.push(end);
            r.active().set_count(3);
            end[0] == 5
        });
        assert_eq!(rays, [[3, 0, 0], [5, 0, 0]]);
        assert_eq!(winner, Some(a));
        let range = Query { mode: 1, ..query };
        assert_eq!(search::find(r, source, range, no_draw, no_ray), Some(c));
        r.set_u8(c.key() + fields::DAMAGE_KIND, 0);
        r.set_u32(c.key() + X, 512);
        assert_eq!(search::find(r, source, range, no_draw, no_ray), Some(a));
        r.set_u32(b.key() + X, 512);
        assert_eq!(search::find(r, source, range, no_draw, no_ray), Some(b));
    });
}
