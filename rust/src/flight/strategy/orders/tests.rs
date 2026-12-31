use super::super::tests::captain;
use super::*;

#[test]
fn regular_purchases_touch_only_the_destination_balance_and_reserved_force() {
    captain(|plane| {
        let r = plane.r;
        // Literal offsets are the mission scripts' view. The actor counts,
        // other pilot and other queues must remain untouched.
        for (destination, queue, reserved, cost) in [
            (Destination::Home(Ground), 176, 116, 1),
            (Destination::Home(Air), 180, 120, 1),
            (Destination::Post(0, Ground), 192, 116, 2),
            (Destination::Post(0, Air), 196, 120, 2),
            (Destination::Post(1, Ground), 200, 116, 2),
            (Destination::Post(1, Air), 204, 120, 2),
            (Destination::Post(2, Air), 212, 120, 2),
            (Destination::Post(3, Air), 220, 120, 2),
        ] {
            for field in (100..224).step_by(4) {
                r.set_u32(plane.session() + field, 1000 + field);
            }
            plane.reserve(destination, 3);
            for field in (100..224).step_by(4) {
                let expected = 1000 + field + 3 * u32::from(field == queue || field == reserved)
                    - 3 * cost * u32::from(field == 104);
                assert_eq!(plane.field(field), expected, "queue {queue} field {field}");
            }
        }
    });
}

#[test]
fn each_step_of_a_purchase_reads_the_current_session() {
    use crate::actors::SESSION;
    captain(|plane| {
        let r = plane.r;
        // Make a single write move the session by one word. Observe the
        // order of writes without instrumenting the production path.
        let original = SESSION - 176;
        r.set_u32(SESSION, original);
        r.set_u32(original + 108, 12);
        plane.reserve(Destination::Home(Ground), 4);
        assert_eq!(plane.session(), original + 4);
        assert_eq!(r.u32(original + 108), 8);
        assert_eq!(r.u32(original + 120), 4);

        let original = SESSION - 104;
        r.set_u32(SESSION, original);
        plane.reserve(Destination::Home(Ground), 4);
        assert_eq!(r.u32(original + 176), 4);
        assert_eq!(plane.session(), original - 4);
        assert_eq!(r.u32(original + 112), 4);
    });
}

#[test]
fn escort_uses_the_difficulty_after_the_draw_and_accepts_exact_funds_and_room() {
    captain(|plane| {
        let r = plane.r;
        r.set_u32(plane.session() + 164, 2);
        for (force, selected, untouched, queue, needed) in
            [(Ground, 116, 120, 200, 7), (Air, 120, 116, 204, 4)]
        {
            for (extra, short, bought) in [(0, 0, true), (1, 0, false), (0, 1, false)] {
                let start = 20 - needed + extra;
                let funds = 2 * needed - short;
                r.set_u32(plane.session() + LEVEL, 0);
                r.set_u32(plane.session() + 104, funds);
                r.set_u32(plane.session() + selected, start);
                r.set_u32(plane.session() + untouched, 21);
                r.set_u32(plane.session() + queue, 1);
                let draws = core::cell::Cell::new(0);
                plane.escort_orders(
                    &|| {
                        draws.set(draws.get() + 1);
                        r.set_u32(plane.session() + LEVEL, 8);
                        0
                    },
                    force,
                );
                assert_eq!(draws.get(), 1);
                let units = if bought { needed } else { 0 };
                assert_eq!(plane.field(queue), 1 + units);
                assert_eq!(plane.field(selected), start + units);
                assert_eq!(plane.field(untouched), 21);
                assert_eq!(plane.field(104), funds - units * 2);
            }
        }
    });
}

#[test]
fn patrol_reads_difficulty_before_the_draw_and_the_home_bonus_after_it() {
    captain(|plane| {
        let r = plane.r;
        let session = plane.session();
        r.set_u32(session + 160, 2);
        r.set_u32(session + LEVEL, 0);
        r.set_u32(session + 104, 12);
        plane.patrol_ground(&|| {
            r.set_u32(session + LEVEL, 8);
            2
        });
        assert_eq!(plane.field(192), 6);
        assert_eq!(plane.field(116), 6);
        assert_eq!(plane.field(104), 0);

        r.set_u32(session + 160, 0);
        r.set_u32(session + LEVEL, 1);
        r.set_u32(session + 104, 13);
        r.set_u32(session + 116, 0);
        plane.patrol_ground(&|| {
            r.set_u32(session + LEVEL, 8);
            r.set_u32(session + 132, 4);
            0
        });
        assert_eq!(plane.field(176), 13);
        assert_eq!(plane.field(116), 13);
        assert_eq!(plane.field(104), 0);
    });
}

#[test]
fn post_priority_payment_and_stopping_balance() {
    captain(|plane| {
        let r = plane.r;
        for policy in [0, 1] {
            r.set_u8(plane.state() + POLICY, policy);
            for occupied in 0u32..16 {
                for initial in -1i32..=200 {
                    r.set_u32(plane.session() + POINTS, initial as u32);
                    for i in 0..4 {
                        r.set_u32(plane.session() + 160 + 4 * i, occupied >> i & 1);
                    }
                    let missed = plane.claim_posts();
                    let free = 4 - occupied.count_ones() as i32;
                    let bought = (initial / 30).min(free);
                    assert_eq!(plane.amount(POINTS), initial - 30 * bought);
                    assert_eq!(missed, initial < 30 && free != 0);
                    if occupied == 0 && initial == 100 {
                        let acquired =
                            (0..4).fold(0, |mask, i| mask | (u32::from(plane.post_owned(i)) << i));
                        assert_eq!(acquired, if policy == 0 { 0x0e } else { 0x0b });
                    }
                }
            }
        }
    });
}

#[test]
fn patrol_pays_before_testing_ground_capacity_and_accepts_exact_funds() {
    captain(|plane| {
        let r = plane.r;
        r.set_u32(plane.session() + GROUND_RESERVED, 20);
        r.set_u32(plane.session() + AIR_RESERVED, 1);
        for balance in [49, 50, 51, 0x80000000, u32::MAX] {
            r.set_u32(plane.session() + POINTS, balance);
            r.set_u32(plane.session() + 184, 0);
            plane.patrol_orders(&Survey::default(), &|| panic!(), false);
            let paid = u32::from((balance as i32) >= 50);
            assert_eq!(plane.field(POINTS), balance - paid * 50);
            assert_eq!(plane.field(184), paid);
            assert_eq!(plane.field(GROUND_RESERVED), 20);
        }
    });
}

#[test]
fn all_levels_and_both_patrol_policies_respect_live_category_counts() {
    const RELEASED: u32 = 48;
    const ADMITTED: u32 = 50;
    captain(|plane| {
        let r = plane.r;
        for level in 0..10 {
            r.set_u32(plane.session() + LEVEL, level);
            for policy in 0..3 {
                r.set_u8(plane.state() + POLICY, policy);
                for count in 0..=21 {
                    r.set_u32(plane.session() + GROUND_RESERVED, count);
                    let bypass = (policy == 0 && level < 6) || (policy == 1 && level < 8);
                    let enough_room = count + level <= 14;
                    r.set_u16(plane.state() + ADMITTED, 1);
                    r.set_u16(plane.state() + RELEASED, 1);
                    assert_eq!(plane.patrol_permitted(false), bypass && enough_room);
                    r.set_u16(plane.state() + ADMITTED, 2);
                    assert_eq!(plane.patrol_permitted(true), bypass && enough_room);
                    assert_eq!(plane.patrol_permitted(false), enough_room);
                }
            }
        }
    });
}

#[test]
fn batch_limits_costs_and_full_outpost_bonus() {
    for d in 0..10 {
        for count in 0..=21 {
            for word in 0..16 {
                for player_posts in [3, 4] {
                    let orders = [
                        Order::Escort(0, Ground),
                        Order::Escort(0, Air),
                        Order::PatrolPost(0),
                        Order::PatrolHome { player_posts },
                    ];
                    let random = word as i32;
                    let requests = [
                        5 + d / 4 + random % 8,
                        2 + d / 4 + random % 4,
                        d + 4 + d / 4 + random % 8,
                        d + 6 + random % 4 + if player_posts == 4 { 6 } else { 0 },
                    ];
                    for (i, order) in orders.iter().enumerate() {
                        let (request, minimum) = order.request(d, word);
                        let units = request.min(capacity(count));
                        assert_eq!(units, requests[i].min(20 - count));
                        assert_eq!(minimum, [7, 4, d + 6, d + 6][i]);
                        assert_eq!(
                            order.destination().price(units) as i32,
                            if i == 3 { units } else { units * 2 }
                        );
                    }
                }
            }
        }
    }
}

#[test]
fn air_defense_adjusts_after_capping_and_posts_keep_five_points() {
    for word in 0..16 {
        let proposed = (word % 4) as i32;
        for air in 0..=21 {
            for funds in -4..75 {
                let n = proposed.min(20 - air);
                let remaining = funds - 5;
                let affordable = if 2 * n > remaining { remaining / 2 } else { n };
                assert_eq!(post_defense(word, air, funds), affordable);
                for quarter in 0..3 {
                    let capped = (proposed + 4 + quarter).min(20 - air).min(funds);
                    assert_eq!(
                        air_defense(quarter, word, air, funds),
                        capped - 4 + 2 * quarter
                    );
                }
            }
        }
    }
}

#[test]
fn sky_fortress_uses_strict_unsigned_funds_and_always_spends_the_draw() {
    captain(|plane| {
        let r = plane.r;
        r.set_u32(plane.session() + AIR_RESERVED, 10);
        for word in 0..16 {
            let limit = 65 + word % 8;
            for balance in [0, limit, limit + 1, u32::MAX] {
                r.set_u32(plane.session() + POINTS, balance);
                r.set_u32(plane.session() + 188, 0);
                let draws = core::cell::Cell::new(0);
                plane.defense_orders(&Survey::default(), &|| {
                    draws.set(draws.get() + 1);
                    word
                });
                assert_eq!(draws.get(), 1);
                let paid = u32::from(balance > limit);
                assert_eq!(plane.field(188), paid);
                assert_eq!(plane.field(POINTS), balance - paid * 50);
            }
        }
    });
}
