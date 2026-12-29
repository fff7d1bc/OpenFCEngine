use super::*;
use crate::records::fixture;
use core::cell::RefCell;

const REGION: u32 = 0x4a1000;
const A: u32 = 0x4a2000;
const B: u32 = A + 256;

#[test]
fn signed_geometry_and_strict_boundary() {
    for (layer, rank) in [(0, -1), (1, -2), (2, 0), (-1, -3)] {
        assert_eq!(terrain::layer_rank(layer), rank);
    }
    for value in i16::MIN..=i16::MAX {
        let n = i32::from(value);
        let half = if n < 0 { -((-n) >> 1) } else { n >> 1 };
        assert_eq!(i32::from(half_extent(value as u16) as i16), half);
        assert_eq!(center(value as u16), n * 256);
        assert_eq!(extent(value as u16), n * 16);
    }
    for side in [-1, 1] {
        for distance in 36..=38 {
            assert_eq!(inside(768 + side * distance, 3, 2, 5), distance == 36);
        }
    }
    assert!(!inside(i32::MIN, 0, 1, 0));
    assert!(inside(i32::MAX, 0, u16::MAX, 0));
}

#[test]
fn contact_reads_flags_and_class_after_script_then_after_retirement() {
    fixture(0x4a0000, 65536, |r| {
        let actor = Actor::at(A).unwrap();
        for field in [0, 2, 4] {
            r.set_u16(REGION + HALF + field, 1);
        }
        r.set_u32(REGION + SCRIPT, 89);
        r.set_u8(A + 22, class::PLAYER);
        r.set_u32(A + pilots::BLOCK, B);
        r.set_u32(B + 64, 1);
        r.set_u8(REGION + FLAGS, CHECK_PLAYER);
        assert!(!contact(
            r,
            REGION,
            actor,
            |_, _| unreachable!(),
            |_| unreachable!()
        ));
        r.set_u32(B + 64, 0);
        r.set_u16(A + 20, 0xc123);
        for flags in 0..=u8::MAX {
            actor.set_flags(r, 7);
            r.set_u8(A + 22, class::PLAYER);
            r.set_u8(REGION + FLAGS, CHECK_PLAYER);
            let consumed = contact(
                r,
                REGION,
                actor,
                |script, number| {
                    assert_eq!((script, number), (89, 0x4123));
                    r.set_u8(A + 22, 3);
                    r.set_u8(REGION + FLAGS, RETIRE);
                },
                |retired| {
                    assert_eq!(retired.flags(r), RETIRING | 7);
                    r.set_u8(REGION + FLAGS, flags);
                },
            );
            assert_eq!(actor.flags(r), RETIRING | 7);
            assert_eq!(consumed, flags & 2 == 0);
        }
    });
}

#[test]
fn numbered_search_compares_unsigned_actor_tags_and_signed_distance() {
    fixture(0x4a0000, 0x80000, |r| {
        r.active().set_count(1);
        r.active().set(0, Actor::at(A));
        r.active().set(1, Actor::at(B));
        for actor in [A, B] {
            r.set_u32(actor + 8, 1);
            r.set_u16(actor + 20, 0x4123);
        }
        let nearest = |filter| encounters::nearest(r, REGION, filter).map(Actor::key);
        for kind in 0..=u8::MAX {
            r.set_u8(A + 22, kind);
            assert_eq!(nearest(0x4123).is_some(), !matches!(kind, 18 | 21));
        }
        assert_eq!(nearest(0x123), None);
        for (number, filter) in [(0xc123, 0x4123), (0x8000, i16::MIN), (0xfffe, -2)] {
            r.set_u16(A + 20, number);
            assert_eq!(nearest(filter), None);
        }
        r.set_u16(A + 20, 0x4123);
        r.active().set_count(2);
        r.set_u32(A + 80, (-7i32) as u32);
        r.set_u32(A + 88, 3);
        r.set_u32(B + 80, 3);
        r.set_u32(B + 88, (-7i32) as u32);
        assert_eq!(nearest(0x4123), Some(A));
        r.set_u32(B + 80, 0x80000000);
        r.set_u32(B + 88, 0);
        assert_eq!(nearest(0x4123), Some(B));
        for id in [0, 0x80000000] {
            r.set_u32(B + 8, id);
            assert_eq!(nearest(0x4123), Some(A));
        }
    });
}

#[derive(Default)]
struct Visits(RefCell<Vec<u32>>);
impl Encounters for Visits {
    fn draw(&self) -> u32 {
        self.0.borrow_mut().push(0);
        u32::MAX
    }
    fn contact(&self, r: Records<'_>, region: u32, actor: Actor) -> bool {
        self.0.borrow_mut().push(actor.key());
        r.set_u16(region + FILTER, u16::MAX);
        false
    }
    fn release(&self, region: u32) {
        self.0.borrow_mut().push(region);
    }
}

#[test]
fn switching_to_players_resumes_the_slot_cursor() {
    fixture(0x4a0000, 0x80000, |r| {
        r.set_u32(HEAD, REGION);
        r.active().set_count(1);
        r.active().set(0, Actor::at(A));
        r.set_u32(A + 8, 1);
        r.set_player(1, B);
        let visits = Visits::default();
        update(r, 1, &visits);
        // A numbered scan has already passed the first active slot.
        assert_eq!(visits.0.take(), [0, A]);
        assert_eq!(r.u16(REGION + DELAY), 1262);
        r.set_u16(REGION + FILTER, 0);
        update(r, 1262, &visits);
        // Without a search, switching inside the script visits slot two.
        assert_eq!(visits.0.take(), [A, B]);
        update(r, 0, &visits);
        assert_eq!(visits.0.take(), [B]);
    });
}

#[test]
fn scan_compares_signed_elapsed_then_stores_only_the_low_half() {
    fixture(0x4a0000, 0x80000, |r| {
        r.set_u32(HEAD, REGION);
        let visits = Visits::default();
        for (delay, elapsed, result, draws) in [
            (600, 599, 1, 0),
            (600, 600, 0, 0),
            (600, 601, 1263, 1),
            (u16::MAX, 65536, 662, 1),
            (0, u32::MAX, 1, 0),
            (0, 0x80000000, 0, 0),
        ] {
            r.set_u16(REGION + DELAY, delay);
            update(r, elapsed, &visits);
            assert_eq!(r.u16(REGION + DELAY), result);
            assert_eq!(visits.0.take().len(), draws);
        }
    });
}

#[test]
fn enabling_does_not_cancel_removal_and_freeing_the_head_ends_the_turn() {
    fixture(0x4a0000, 65536, |r| {
        r.set_u32(HEAD, REGION);
        r.set_u32(REGION + NEXT, A);
        r.set_u16(REGION + DELAY, 3);
        r.set_u8(A + PENDING, 1);
        let visits = Visits::default();
        message(r, 0, 124, 0);
        assert_eq!(r.u8(REGION + FLAGS), 16);
        assert_eq!(r.u8(A + FLAGS), 0);
        message(r, 0, 124, 0x10001);
        message(r, 0, 124, 1);
        assert_eq!(r.u16(REGION + DELAY), 0);
        assert_eq!(r.u8(REGION + FLAGS), 0);
        update(r, 1, &visits);
        assert_eq!(visits.0.take(), [REGION]);
        assert_eq!(r.u32(HEAD), A);
    });
}
