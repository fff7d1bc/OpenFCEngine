use super::*;
use crate::{
    actors::{PLAYER_COUNT, SESSION, wreckage::Tick},
    records::fixture,
};
use core::cell::Cell;

const ITEM: u32 = 0x10000;
const DEF: u32 = 0x11000;
const FIRST: u32 = 0x12000;
const SECOND: u32 = 0x13000;
const REPLACEMENT: u32 = 0x14000;
const BODY: u32 = 0x15000;
const BLOCK: u32 = 0x16000;

struct Observe<'a> {
    r: Records<'a>,
    meter: Cell<i32>,
    retirements: Cell<u32>,
    restores: Cell<u32>,
    replace: bool,
    mode_after_meter: Option<u32>,
}

impl Events for Observe<'_> {
    fn floor(&self, _: Vec3, rank: i32) -> i32 {
        assert_eq!(rank, -3);
        self.r.set_u16(DEF + 40, -2i16 as u16);
        20
    }
    fn meter(&self, block: u32, health: i32) {
        self.meter.set(health);
        if block == BLOCK
            && let Some(mode) = self.mode_after_meter
        {
            self.r.set_u32(self.r.u32(SESSION) + 92, mode);
        }
        if self.replace && block == BLOCK {
            self.r.set_player(1, REPLACEMENT);
            self.r.set_u8(FIRST + 32, 1);
        }
    }
    fn injury(&self, actor: Actor, previous: i32) {
        assert_eq!((actor.key(), previous), (FIRST, 40));
        self.r.set_u32(ITEM + 200, ONCE);
    }
    fn retire(&self, item: Actor) {
        assert_eq!(item.key(), ITEM);
        self.retirements.set(self.retirements.get() + 1);
    }
    fn restore(&self, captain: Actor) {
        assert_eq!(captain.key(), SECOND);
        self.restores.set(self.restores.get() + 1);
        self.r.set_u32(ITEM + 200, ONCE);
    }
    fn script(&self, program: u32, number: u16, pad: Actor) {
        assert_eq!((program, number, pad.key()), (DEF, 0x4123, ITEM));
        self.r.set_u32(FIRST + 172, BLOCK + 1000);
        self.r.set_u32(FIRST + 220, BODY);
        self.r.set_u16(ITEM + 204, 5);
    }
    fn effect(&self, recipient: Actor, proxy: Actor) {
        assert_eq!((recipient.key(), proxy.key()), (FIRST, BODY));
        assert_eq!(self.r.u16(BLOCK + 1160), 1);
        self.r.set_u32(ITEM + 208, SECOND);
    }
}

fn actors(f: impl FnOnce(Records<'_>, Observe<'_>, Actor, Actor)) {
    fixture(0, 0x520000, |r| {
        let events = Observe {
            r,
            meter: Cell::new(0),
            retirements: Cell::new(0),
            restores: Cell::new(0),
            replace: false,
            mode_after_meter: None,
        };
        r.set_player(0, FIRST);
        r.set_player(1, SECOND);
        r.set_u32(SESSION, 0x20000);
        r.set_u32(PLAYER_COUNT, 2);
        for (i, player) in [FIRST, SECOND, REPLACEMENT].into_iter().enumerate() {
            r.set_u8(player + 22, class::PLAYER);
            r.set_u16(player + 28, 40);
            r.set_u16(player + 30, 100);
            r.set_u32(player + 172, BLOCK + i as u32 * 1000);
        }
        r.set_u8(BODY + 22, class::PLAYER_PROXY);
        r.set_u32(BODY + 180, FIRST);
        r.set_u32(ITEM + 8, u32::MAX);
        r.set_u8(DEF + 36, 255);
        f(
            r,
            events,
            Actor::at(ITEM).unwrap(),
            Actor::at(FIRST).unwrap(),
        );
    });
}

#[test]
fn signed_periods_wrap_before_clamping_and_keep_the_remainder() {
    for rate in [0, 1, -1, 2, 7, -7, -65538, i32::MAX, i32::MIN] {
        assert_eq!(period(rate), 1);
    }
    assert_eq!((period(65536), period(65538)), (300, 299));
    assert_eq!(step(9, 10), None);
    assert_eq!(step(10, 10), Some((1, 0)));
    assert_eq!(step(35, 10), Some((3, 5)));
    assert_eq!(step(i32::MIN, 10), None);
    assert_eq!(step(17, 0), Some((0, 17)));
    assert_eq!(step(-1, 0), None);
    assert_eq!(step(17, -5), Some((-3, 2)));
}

#[test]
fn loose_volume_is_open_and_compares_wrapped_magnitudes() {
    actors(|r, events, item, player| {
        for offset in [180, 184, 188] {
            r.set_u32(ITEM + offset, 10);
        }
        r.set_u32(ITEM + 200, ONCE);
        for (delta, inside) in [
            (0, true),
            (10, false),
            (-10, false),
            (9, true),
            (-9, true),
            (i32::MIN, true),
        ] {
            r.set_u32(ITEM + 80, delta as u32);
            events.retirements.set(0);
            collect(r, &events, item, player);
            assert_eq!(events.retirements.get(), u32::from(inside));
        }
        r.set_u32(ITEM + 180, 0x80000000);
        events.retirements.set(0);
        collect(r, &events, item, player);
        assert_eq!(events.retirements.get(), 0);
    });
}

#[test]
fn initialize_after_floor_then_spin_with_signed_rate() {
    actors(|r, events, item, _| {
        r.set_u8(DEF + 37, 1);
        r.set_u16(DEF + 38, 1);
        r.set_u16(DEF + 42, -7i16 as u16);
        r.set_u16(DEF + 44, 5);
        r.set_u16(DEF + 46, 2);
        r.set_u32(DEF + 48, 65536);
        r.set_u32(DEF + 52, 0x80);
        r.set_u16(DEF + 56, u16::MAX);
        r.set_u16(DEF + 58, -218i16 as u16);
        initialize(r, &events, item, DEF);
        assert_eq!(r.u32(ITEM + 192), 8);
        assert_eq!(r.u32(ITEM + 204), 300);
        assert_eq!(r.u32(ITEM + 180) as i32, -112);
        assert_eq!(r.u16(ITEM + 110), 5);
        assert_eq!(r.u32(ITEM + 104), 80);
        assert_eq!(r.u32(ITEM + 84) as i32, -12);
        r.set_u8(CLOCK, 128);
        update(r, item, 5);
        assert_eq!(r.u16(ITEM + 198), 4091);
        assert_eq!(item.flags(r), 0x02800001);
    });
}

#[test]
fn recheck_the_next_slot_and_the_one_shot_bit_after_health_callbacks() {
    actors(|r, mut events, item, _| {
        events.replace = true;
        for offset in [180, 184, 188] {
            r.set_u32(ITEM + offset, 1);
        }
        r.set_u32(ITEM + 200, HEALTH | IMMEDIATE | 0xc0000);
        collect(r, &events, item, Actor::at(BODY).unwrap());
        assert_eq!(
            (
                r.u16(FIRST + 28),
                r.u16(SECOND + 28),
                r.u16(REPLACEMENT + 28)
            ),
            (100, 40, 100)
        );
        assert_eq!((r.u16(BLOCK + 804), r.u16(BLOCK + 806)), (13500, 6000));
        assert_eq!(r.u32(BLOCK + 2804), 0);
        assert_eq!(events.retirements.get(), 1);
    });
}

#[test]
fn partner_eligibility_uses_the_mode_after_the_first_meter_update() {
    actors(|r, mut events, _, player| {
        for (start, after, expected) in [(0, 1, 40), (1, 0, 47)] {
            r.set_u32(0x20000 + 92, start);
            events.mode_after_meter = Some(after);
            r.set_u16(SECOND + 28, 40);
            Amount::immediate(7).award(r, &events, Some(player), HEALTH);
            assert_eq!(r.u16(SECOND + 28), expected);
        }
    });
}

#[test]
fn only_shared_sessions_can_heal_a_second_player() {
    actors(|r, events, _, player| {
        for (count, mode, shared) in [
            (1, 0, false),
            (-1, 0, false),
            (2, 0, true),
            (3, 0, true),
            (2, 1, false),
            (2, 256, false),
        ] {
            r.set_u32(PLAYER_COUNT, count as u32);
            r.set_u32(0x20000 + 92, mode);
            r.set_u16(SECOND + 28, 40);
            Amount::immediate(7).award(r, &events, Some(player), HEALTH);
            assert_eq!(r.u16(SECOND + 28), if shared { 47 } else { 40 });
        }
    });
}

#[test]
fn only_immediate_negative_amounts_replace_health_and_meter_sees_all_bits() {
    actors(|r, events, _, player| {
        Amount::immediate(i32::MIN).heal(r, &events, player);
        assert_eq!(player.health(r), 100);
        r.set_u16(FIRST + 28, 80);
        Amount::immediate(21).heal(r, &events, player);
        assert_eq!(events.meter.get(), 100);
        r.set_u16(FIRST + 28, u16::MAX);
        Amount::immediate(1).heal(r, &events, player);
        assert_eq!(events.meter.get(), 0);
        r.set_u16(FIRST + 28, 32767);
        Amount::immediate(i32::MAX).heal(r, &events, player);
        assert_eq!(events.meter.get(), -2147450882);
        assert_eq!(player.health(r), 32766);
        Amount::periodic(i32::MAX).heal(r, &events, player);
        assert_eq!(events.meter.get(), 100);
        Amount::periodic(-3).heal(r, &events, player);
        assert_eq!(events.meter.get(), 94);
    });
}

#[test]
fn primary_fourth_slot_is_filled_before_boost_zero_reads_it() {
    actors(|r, events, _, player| {
        let weapon = 0x4c9678;
        r.set_u32(weapon + 6 * 84, 1);
        r.set_u8(weapon, 12);
        r.set_u16(weapon + 8, 15);
        r.set_u16(weapon + 40, 11);
        r.set_u8(weapon + 42, 7);
        r.set_u8(BLOCK + 144, 12);
        r.set_u8(BLOCK + 147, 12);
        Amount::immediate(-1).award(r, &events, Some(player), 0x18);
        assert_eq!(r.u16(BLOCK + 138), 11);
        assert_eq!(r.u8(BLOCK + 147), 12); // positive after slot 3, no swap
        Amount::immediate(-1).award(r, &events, Some(player), 0x80);
        assert_eq!(r.u16(BLOCK + 144), 11);
    });
}

#[test]
fn captain_handles_all_nonnegative_pickup_health_including_zero() {
    actors(|r, events, item, _| {
        r.set_u8(SECOND + 22, class::CAPTAIN);
        let captain = Actor::at(SECOND).unwrap();
        r.set_u32(ITEM + 92, 0x3000);
        for health in 0..=u16::MAX {
            r.set_u16(ITEM + 28, health);
            assert_eq!(query(r, &events, item, captain), health >= 0x8000);
        }
        r.set_u16(ITEM + 28, 0);
        r.set_u32(ITEM + 92, 0x2fff);
        r.set_u32(ITEM + 200, HEALTH);
        assert!(!query(r, &events, item, captain));
        assert_eq!((events.restores.get(), events.retirements.get()), (1, 1));
    });
}

#[test]
fn pad_contacts_only_open_idle_or_arm_ready_and_retain_a_missing_owner() {
    actors(|r, events, pad, player| {
        r.set_u16(DEF + 42, -1024i16 as u16);
        r.set_u8(DEF + 37, 8);
        r.set_u16(DEF + 38, 1);
        r.set_u32(DEF + 44, 0x10);
        pad::initialize(r, &events, pad, DEF, || DEF + 100);
        assert_eq!(r.u32(ITEM + 180), IMMEDIATE | 0x10);
        assert_eq!(r.u16(ITEM + 198), -1024i16 as u16);
        r.set_u8(CLOCK, 128);
        assert_eq!(pad::attributes(r, pad), FLASH);
        r.set_u32(ITEM + 104, 1);
        r.set_u32(ITEM + 96, 0);
        pad::query(r, pad, player);
        assert_eq!(r.u8(ITEM + 189), 0);
        r.set_u16(ITEM + 198, 0);
        for mode in 0..=255 {
            r.set_u8(ITEM + 189, mode);
            assert_eq!(pad::visible(r, pad), matches!(mode, 2 | 5));
            pad::query(r, pad, player);
            assert_eq!(
                r.u8(ITEM + 189),
                match mode {
                    0 => 1,
                    2 => 5,
                    _ => mode,
                }
            );
        }
        assert_eq!((r.u16(ITEM + 204), r.u32(ITEM + 208)), (400, FIRST));
        r.set_u8(ITEM + 189, 2);
        r.set_u32(BODY + 180, 0);
        pad::query(r, pad, Actor::at(BODY).unwrap());
        assert_eq!((r.u8(ITEM + 189), r.u32(ITEM + 208)), (5, 0));
    });
}

#[test]
fn pad_rereads_block_proxy_timer_and_recipient_after_their_callbacks() {
    actors(|r, events, pad, _| {
        r.set_u8(ITEM + 189, 5);
        r.set_u16(ITEM + 204, 400);
        r.set_u32(ITEM + 208, FIRST);
        r.set_u32(ITEM + 156, DEF);
        r.set_u8(DEF, 1);
        r.set_u16(FIRST + 20, 0xc123);
        pad::update(r, &events, pad, 8, &Tick::new());
        assert_eq!(r.u16(ITEM + 204), 0xfffd);
        assert_eq!(r.u8(ITEM + 189), 3);
        assert_eq!((r.u16(BLOCK + 160), r.u16(BLOCK + 1160)), (0, 0));
        assert_eq!(r.u32(ITEM + 208), SECOND);
    });
}

#[test]
fn active_timer_checks_equality_before_subtracting_and_can_repeat() {
    actors(|r, events, pad, _| {
        r.set_u8(ITEM + 189, 5);
        r.set_u32(ITEM + 180, HEALTH | 0x10);
        r.set_u16(ITEM + 196, 1);
        r.set_u16(ITEM + 204, 401);
        r.set_u32(ITEM + 208, FIRST);
        let tick = Tick::new();
        for (elapsed, health) in [(1, 40), (0, 41), (0, 42), (65537, 43), (1, 43)] {
            pad::update(r, &events, pad, elapsed, &tick);
            assert_eq!(r.u16(FIRST + 28), health);
        }
        assert_eq!(r.u16(ITEM + 204), 398);
        assert_eq!(r.u16(ITEM + 200), 4096 - 48);
    });
}

#[test]
fn empty_pad_recipient_still_shares_health_but_a_proxy_losing_its_owner_does_not() {
    actors(|r, events, pad, _| {
        r.set_u8(ITEM + 189, 5);
        r.set_u32(ITEM + 180, HEALTH | 0xc0000);
        r.set_u16(ITEM + 196, 5);
        r.set_u16(ITEM + 204, 400);
        let tick = Tick::new();
        pad::update(r, &events, pad, 0, &tick);
        assert_eq!((r.u16(FIRST + 28), r.u16(SECOND + 28)), (45, 45));
        assert_eq!((r.u32(BLOCK + 804), r.u32(BLOCK + 1804)), (0, 0));
        r.set_u32(ITEM + 208, BODY);
        r.set_u32(BODY + 180, 0);
        pad::update(r, &events, pad, 0, &tick);
        assert_eq!((r.u16(FIRST + 28), r.u16(SECOND + 28)), (45, 45));
    });
}

#[test]
fn pad_approach_is_strict_in_both_planes_and_uses_signed_radius() {
    actors(|r, _, pad, player| {
        r.set_u8(ITEM + 188, 1);
        r.set_u16(ITEM + 186, 1);
        for (x, y, radius, accepted) in [
            (0, 0, i32::MIN, false),
            (0, 0, 0, false),
            (9, 0, 10, true),
            (10, 0, 10, false),
            (0, -10, 10, false),
            (0, -9, 10, true),
        ] {
            r.set_u8(ITEM + 189, 2);
            r.set_u32(ITEM + 92, x as u32);
            r.set_u32(ITEM + 96, y as u32);
            r.set_u32(ITEM + 104, radius as u32);
            pad::query(r, pad, player);
            assert_eq!(r.u8(ITEM + 189) == 5, accepted);
        }
    });
}

#[test]
fn boost_masks_reverse_the_item_rotation() {
    actors(|r, events, pad, _| {
        let tick = Tick::new();
        for mask in 0..=u8::MAX {
            r.set_u8(ITEM + 189, 2);
            r.set_u8(ITEM + 180, mask);
            r.set_u16(ITEM + 200, 4091);
            pad::update(r, &events, pad, 3, &tick);
            assert_eq!(r.u16(ITEM + 200), if mask < 16 { 7 } else { 4043 });
        }
    });
}
