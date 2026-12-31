use super::*;
use crate::records::fixture;
use std::cell::RefCell;

const PULSE: u32 = 0x4b0000;
const DOME: u32 = PULSE + 512;
const OWNER_KEY: u32 = DOME + 512;
const PLAYER_DATA: u32 = OWNER_KEY + 1024;
const VARIANT: u32 = PLAYER_DATA + 512;

#[derive(Default)]
struct Pool {
    state: u32,
    mesh: u32,
    calls: RefCell<Vec<u32>>,
}

impl Storage for Pool {
    fn allocate(&self, bytes: u32) -> u32 {
        assert_eq!(bytes, 432);
        self.calls.borrow_mut().push(1);
        self.state
    }
    fn release(&self, key: u32) {
        assert_eq!(key, PULSE);
        self.calls.borrow_mut().push(4);
    }
    fn dome(&self, _: Records<'_>, size: i16, flags: u8) -> u32 {
        assert_eq!((size, flags), (256, 9));
        self.calls.borrow_mut().push(2);
        self.mesh
    }
    fn release_dome(&self, r: Records<'_>, key: u32) {
        assert_eq!(key, DOME);
        assert_eq!(r.u32(SLOTS), PULSE);
        self.calls.borrow_mut().push(3);
    }
    fn create_pool(&self, _: Records<'_>, key: u32, stride: u32, count: u32) {
        assert_eq!(stride, if key == POINTS { 56 } else { 96 });
        assert_eq!(count, 10);
        self.calls.borrow_mut().push(key);
    }
    fn release_pool(&self, _: Records<'_>, key: u32) {
        self.calls.borrow_mut().push(key);
    }
}

fn equipped(test: impl FnOnce(Records<'_>, Actor)) {
    fixture(0x4a0000, 0x80000, |r| {
        let actor = Actor::at(OWNER_KEY).unwrap();
        r.set_u8(OWNER_KEY + 22, PLAYER);
        r.set_u32(OWNER_KEY + 172, PLAYER_DATA);
        r.set_u16(OWNER_KEY + 110, 0x9001);
        test(r, actor);
    });
}

#[test]
fn failed_dome_frees_its_state_without_publishing_a_slot() {
    equipped(|r, actor| {
        let mut pool = Pool::default();
        begin(r, &pool);
        assert_eq!(reserve(r, &pool, actor, 1), None);
        pool.state = PULSE;
        assert_eq!(reserve(r, &pool, actor, 1), None);
        assert_eq!(r.u32(SLOTS), 0);
        pool.mesh = DOME;
        assert_eq!(reserve(r, &pool, actor, 1), Some(PULSE));
        assert_eq!(r.u16(PULSE + GOAL), 0x2002);
        end(r, &pool);
        assert_eq!(
            &*pool.calls.borrow(),
            &[POINTS, CHAINS, 1, 1, 2, 4, 1, 2, POINTS, CHAINS, 3, 4]
        );
    });
}

#[test]
fn ended_pulses_cannot_be_drawn_or_released_again() {
    equipped(|r, actor| {
        let pool = Pool {
            state: PULSE,
            mesh: DOME,
            ..Pool::default()
        };
        begin(r, &pool);
        assert_eq!(reserve(r, &pool, actor, 1), Some(PULSE));
        r.set_u16(PULSE + FLAGS, u16::from(ACTIVE));
        let mut drawn = Vec::new();
        visible(r, |dome, _, _, _| drawn.push(dome));
        end(r, &pool);
        visible(r, |dome, _, _, _| drawn.push(dome));
        assert_eq!(drawn, [DOME]);
        assert_eq!(r.u32(SLOTS), 0);

        pool.calls.borrow_mut().clear();
        end(r, &pool);
        assert_eq!(&*pool.calls.borrow(), &[POINTS, CHAINS]);
    });
}

#[test]
fn cooldown_comparison_is_signed_and_a_boost_reverses_both_gates() {
    equipped(|r, actor| {
        let pool = Pool {
            state: PULSE,
            mesh: DOME,
            ..Pool::default()
        };
        let slot = Slot::of(r, actor, 1);
        r.set_u16(slot.amount(Bank::Boost), 1);
        reserve(r, &pool, actor, 1).unwrap();
        r.set_u16(VARIANT + 10, (-7i16) as u16);
        r.set_u16(VARIANT + 12, 42);
        r.set_u8(DOME + 24, 0xa4);
        for (now, deadline, charged) in [
            (20, 20, false),
            (20, 19, true),
            (0, u32::MAX, true),
            (0x8000_0000, 0x7fff_ffff, false),
        ] {
            r.set_u32(CLOCK, now);
            r.set_u32(PULSE + EXPIRY, deadline);
            r.set_u16(PULSE + FLAGS, 0);
            assert_eq!(
                trigger(r, &pool, actor, VARIANT + 12, Some(VARIANT)),
                charged
            );
            assert_eq!(r.u32(PULSE + EXPIRY), now.wrapping_add(60));
            if charged {
                assert_eq!(r.u32(PULSE + INTERVAL), (-7i32) as u32);
                assert_eq!(r.u16(PULSE + AMOUNT), 42);
                assert_eq!(r.u16(PULSE + FLAGS), 5);
                assert_eq!(r.u8(DOME + 24), 0xa0);
                r.set_u16(slot.amount(Bank::Boost), 0);
                assert!(trigger(r, &pool, actor, VARIANT + 12, Some(VARIANT)));
                assert_eq!(r.u16(PULSE + FLAGS), 1);
                assert_eq!(r.u8(DOME + 24), 0xa4);
                r.set_u16(slot.amount(Bank::Boost), 1);
            }
        }
        assert_eq!(&*pool.calls.borrow(), &[1, 2]);
    });
}

#[test]
fn palette_and_every_corrected_limit_match_signed_division_toward_zero() {
    for boost in [false, true] {
        assert_eq!(palette(false, boost), ([96, 48, 0], [127; 3]));
    }
    assert_eq!(palette(true, false), ([64; 3], [96, 48, 0]));
    assert_eq!(palette(true, true), ([64, 64, 96], [127, 96, 0]));
    equipped(|r, _| {
        for goal in i16::MIN..=i16::MAX {
            r.set_u16(VARIANT + 14, goal as u16);
            r.set_u16(VARIANT + 16, goal as u16);
            set_amount(r, PULSE, VARIANT + 12);
            assert_eq!(r.u16(PULSE + LIMIT), goal as u16);
            if goal != i16::MIN {
                r.set_u16(VARIANT + 16, (goal - 1) as u16);
                set_amount(r, PULSE, VARIANT + 12);
                let fallback = i32::from(goal).signum() * (i32::from(goal).abs() * 8 / 5);
                assert_eq!(r.u16(PULSE + LIMIT), fallback as u16);
            }
        }
    });
}
