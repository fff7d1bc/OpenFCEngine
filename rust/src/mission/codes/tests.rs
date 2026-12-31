use super::*;
use crate::actors::fields::BANDS;
use crate::{records::fixture, weapons::ammo::Bank};
use core::cell::Cell;

const BODY: u32 = 0x491000;
const DATA: u32 = 0x492000;
const MATCH: u32 = 0x493000;
const POINTS: u32 = 100;

struct Meter {
    count: Cell<u32>,
    suppress: bool,
}
impl Health for Meter {
    fn initialize(&self, r: Records<'_>, key: u32, limit: i32) {
        assert_eq!(key, DATA + METERS);
        assert_eq!(r.u16(BODY + HEALTH) as i16 as i32, limit);
        self.count.set(self.count.get() + 1);
        if self.suppress {
            r.set_u32(BODY + 36, 0x40000);
        }
    }
    fn injury(&self, _: Records<'_>, actor: Actor, previous: i32) {
        assert_eq!(actor.key(), BODY);
        assert_eq!(previous, -17);
        self.count.set(self.count.get() + 10);
    }
}

fn mission(body: impl FnOnce(Records<'_>, Actor, &Meter)) {
    fixture(0x490000, 0x90000, |r| {
        let actor = Actor::at(BODY).unwrap();
        r.set_player(0, BODY);
        r.set_u32(BODY + pilots::BLOCK, DATA);
        r.set_u32(SESSION, MATCH);
        r.set_u8(BODY + BANDS, 1);
        r.set_u16(BODY + LIMIT, 500);
        r.set_u16(BODY + HEALTH, (-17i16) as u16);
        body(
            r,
            actor,
            &Meter {
                count: Cell::new(0),
                suppress: false,
            },
        );
    })
}

#[test]
fn original_accumulators_retain_their_meaning_with_earlier_keys() {
    use Action::*;
    for (word, action) in [
        (0xfeac, Boost(0)),
        (0x15ee, Boost(1)),
        (0x1d27, Boost(2)),
        (0x722d, Refill(0)),
        (0xe1e1, Refill(1)),
        (0x11d2, Refill(2)),
        (0x3786, Points),
        (0x4eb1, ChangeTexture),
        (0x7788, Finish),
        (0xf0c9, Override),
        (0x3fd863, Jump),
        (0x4e, Restore),
        (0x28f14, RaiseLimit),
    ] {
        assert_eq!(decode(word), Some(action));
        assert_eq!(decode(0xffc00000 | word), Some(action));
    }
}

#[test]
fn short_sequences_recognize_only_restore() {
    mission(|r, _, meter| {
        let hits: Vec<_> = (0..256).filter(|&word| apply(r, meter, word, 0)).collect();
        assert_eq!(hits.len(), 1);
        assert_eq!(decode(hits[0]), Some(Action::Restore));
        assert_eq!(meter.count.get(), 11);
        assert_eq!(r.u16(BODY + HEALTH), 500);
    });
}

#[test]
fn health_raises_the_limit_first_and_rechecks_injury_flags_after_the_meter() {
    mission(|r, _, _| {
        let meter = Meter {
            count: Cell::new(0),
            suppress: true,
        };
        Action::RaiseLimit.apply(r, &meter, 0);
        assert_eq!(meter.count.get(), 1);
        assert_eq!(r.u16(BODY + HEALTH), 32767);
        assert_eq!(r.u16(BODY + LIMIT), 32767);
    });
}

#[test]
fn finish_credits_the_correct_side_and_only_assault_sets_a_countdown() {
    for mode in [0, ASSAULT, 2] {
        for slot in [0, 1] {
            mission(|r, _, host| {
                r.set_u32(MATCH + MODE, mode);
                r.set_u32(MATCH + RESULT_B, u32::MAX);
                Action::Finish.apply(r, host, slot);
                let assault = mode == ASSAULT;
                assert_eq!(r.u32(PHASE), if assault { 0 } else { RESULT });
                assert_eq!(r.u32(COUNTDOWN), if assault { 120 } else { 0 });
                assert_eq!(
                    r.u32(MATCH + RESULT_A),
                    if assault && slot == 0 { 0 } else { u32::MAX }
                );
            });
        }
    }
}

#[test]
fn cosmetic_toggle_is_solo_only_and_points_follow_the_signed_player_index() {
    mission(|r, _, host| {
        r.set_u8(BODY + U_SHIFT, 250);
        r.set_u32(PLAYER_COUNT, 2);
        Action::ChangeTexture.apply(r, host, 1);
        assert_eq!(r.u8(BODY + U_SHIFT), 250);
        r.set_u32(PLAYER_COUNT, 1);
        Action::ChangeTexture.apply(r, host, 0);
        assert_eq!(r.u8(BODY + U_SHIFT), 134);
        r.set_u8(DATA + 193, 255);
        r.set_u32(MATCH + POINTS - 4, u32::MAX);
        Action::Points.apply(r, host, 0);
        assert_eq!(r.u32(MATCH + POINTS - 4), 199);
        Action::Override.apply(r, host, 1);
        assert_eq!(r.u16(OVERRIDE), 256);
        r.set_u8(DATA + JUMP_FLAGS, 0x80);
        Action::Jump.apply(r, host, 0);
        assert_eq!(r.u8(DATA + JUMP_FLAGS), 0x81);
    });
}

#[test]
fn refill_and_boost_keep_the_two_ammunition_banks_separate() {
    mission(|r, actor, host| {
        const TABLE: u32 = 0x4c9678;
        r.set_u32(TABLE + 6 * 84, 3);
        for i in 0..3 {
            let definition = TABLE + i * 84;
            r.set_u8(definition, 3 + i as u8);
            r.set_u8(DATA + 144 + i, 3 + i as u8);
            r.set_u16(definition + 8, 12 + i as u16);
            r.set_u16(definition + 40, 7 + i as u16);
            let slot = Slot::of(r, actor, i);
            Action::Refill(i).apply(r, host, 0);
            assert_eq!(slot.rounds(r, Bank::Primary), 12 + i as i16);
            assert_eq!(slot.rounds(r, Bank::Boost), 0);
            Action::Boost(i).apply(r, host, 0);
            assert_eq!(slot.rounds(r, Bank::Boost), 7 + i as i16);
            assert_eq!(slot.rounds(r, Bank::Primary), 12 + i as i16);
        }
    });
}
