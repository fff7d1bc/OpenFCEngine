use super::*;
use crate::records::fixture;
use core::cell::{Cell, RefCell};

fn world(check: impl FnOnce(Records<'_>)) {
    fixture(0x480000, 0xb0000, check)
}

#[test]
fn labels_and_profile_draws_leave_gaps_untouched() {
    world(|r| {
        r.write_bytes(LABELS, b"Player2\0Player1\0");
        r.write_bytes(NAMES, &[0xa5; 64]);
        r.write_bytes(INITIAL_ARCHIVE, b"demo\0!");
        prepare(r);
        let mut names = [0; 64];
        r.read_bytes(NAMES, &mut names);
        assert_eq!(&names[..8], b"Player1\0");
        assert_eq!(&names[31..39], b"Player2\0");
        assert_eq!(&names[8..31], &[0xa5; 23]);
        assert_eq!(&names[39..], &[0xa5; 25]);
        assert_eq!(r.u32(ROLE), u32::MAX);
        assert_eq!(r.u32(PATH), u32::from_le_bytes(*b"demo"));
        assert_eq!(r.u8(PATH + 5), 0);
        let visit = 0x500000;
        r.set_u32(SESSION, visit);
        r.write_bytes(visit, &[0xcd; 244]);
        defaults(r);
        let read = |offset| r.u32(visit + offset);
        assert_eq!(
            [read(0), read(4), read(8), read(12), read(16), read(20)],
            [3, 0, 0, 1, 4, 0]
        );
        assert_eq!(
            [read(24), read(28), read(32), read(36)],
            [41, 467, 334, 500]
        );
        for (i, word) in [0, 16, 32, 0, 16, 32, 0, 0, 0, 0, 0, 0x48c95c, 0, 0, 0]
            .into_iter()
            .enumerate()
        {
            assert_eq!(read(40 + 4 * i as u32), word);
        }
        assert_eq!(read(100), 0xcdcdcdcd);
        assert_eq!(read(136), 0xcdcdcdcd);
        for offset in [140, 144, 148, 152] {
            assert_eq!(read(offset), 0);
        }
        assert_eq!(read(156), 0xcdcdcdcd);
    });
}

#[test]
fn profile_seed_is_independent_of_gameplay_randomness() {
    let mut seed = 1;
    for value in [41, 18467, 6334, 26500, 19169, 15724, 11478, 29358] {
        assert_eq!(draw(&mut seed), value);
    }
    for upper in 0u32..=65535 {
        for lower in [0, 1, 2, 0x7fff, 0x8000, 0x8001, 0xfffe, 0xffff] {
            let input = (upper << 16) | lower;
            let n = u64::from(input);
            let scaled = (n + (n + n * 3) * 3) << 4;
            let expected = (n + 4 * (((scaled + n) << 8) - n) + 0x269ec3) as u32;
            let mut state = input;
            assert_eq!(draw(&mut state), (expected >> 16) % 32768);
            assert_eq!(state, expected);
        }
    }
}

#[test]
fn partial_startup_still_owns_all_four_results_once() {
    world(|r| {
        let cleanup = Cleanup::idle();
        assert!(!cleanup.take());
        for failed in 0u32..=4 {
            cleanup.begin();
            let requests = RefCell::new(Vec::new());
            let ok = allocate(r, |bytes| {
                let mut requests = requests.borrow_mut();
                let i = requests.len() as u32;
                requests.push(bytes);
                if i == failed { 0 } else { 0x500000 + 256 * i }
            });
            assert_eq!(requests.take(), [244, 400, 128, 128]);
            assert_eq!(ok, failed == 4);
            assert_eq!(r.u8(DEBUG_TEXT), 1);
            assert_eq!(r.u32(PLAYER_COUNT), 1);
            r.set_u32(CLOSING, 1);
            assert!(cleanup.take());
            let freed = RefCell::new(Vec::new());
            release(r, |key| {
                assert!(!cleanup.take());
                freed.borrow_mut().push(key);
            });
            assert_eq!(
                freed.take(),
                (0..4)
                    .map(|i| if i == failed { 0 } else { 0x500000 + 256 * i })
                    .collect::<Vec<_>>()
            );
        }
    });
}

#[test]
fn replay_can_cancel_a_retry_or_supply_the_next_archive() {
    world(|r| {
        r.set_u8(RUNNING, 1);
        r.set_u8(PATH, b'A');
        let visits = RefCell::new(Vec::new());
        let results = Cell::new(0);
        let menus = Cell::new(0);
        missions(
            r,
            |path| {
                visits.borrow_mut().push(r.u8(path));
                r.set_u32(PHASE, phase::RELOAD);
            },
            || {
                let i = results.get();
                results.set(i + 1);
                match i {
                    0 => r.set_u8(PATH, b'B'),
                    1 => r.set_u8(PATH, 0),
                    _ => {}
                }
                i > 1
            },
            || {
                assert_eq!(r.u32(PHASE), 0);
                let i = menus.get();
                menus.set(i + 1);
                if i == 0 { phase::PLAY } else { phase::LEAVE }
            },
        );
        assert_eq!(visits.take(), b"AB");
        assert_eq!((results.get(), menus.get()), (3, 2));
        assert_eq!(r.u8(STARTED), 1);
        assert_eq!(r.u8(RUNNING), 0);
    });
}

#[test]
fn signed_mode_and_credits_choose_the_original_fullscreen_flag() {
    world(|r| {
        for mode in [i32::MIN, -99, -1, 0, 1, i32::MAX] {
            r.set_u32(RENDERER, mode as u32);
            r.set_u8(RESTORE, 0);
            dimensions(r);
            assert_eq!(r.u8(RESTORE), u8::from(mode > 0));
            r.set_u8(GLIDE, 2);
            r.set_u8(THRASH, 3);
            software(r);
            assert_eq!((r.u32(RENDERER), r.u8(GLIDE), r.u8(THRASH)), (0, 0, 0));
        }
        for current in [0, 1, 2, 255] {
            for saved in [0, 1, 2, 255] {
                r.set_u8(RESTORE, current);
                r.set_u8(FULL, saved);
                dimensions(r);
                assert_eq!(credits(r), (current != saved).then_some(current));
                r.set_u32(WIDTH, 1280);
                assert_eq!(credits(r), Some(saved));
                assert_eq!((r.u32(PHASE), r.u8(MENU_ACTIVE)), (phase::LEAVE, 1));
            }
        }
    });
}

#[test]
fn repaint_order_is_card_picture_active_menu_then_clear() {
    world(|r| {
        r.set_u8(MENU_ACTIVE, 1);
        for picture in [i32::MIN, -1, 0, 1, 0x100, i32::MAX] {
            r.set_u32(DISPLAY, picture as u32);
            r.set_u32(CARD, 42);
            assert_eq!(redraw(r), Redraw::Card(42));
            r.set_u32(CARD, 0);
            r.set_u32(PHASE, 0);
            let expected = if picture > 0 {
                Redraw::Picture(picture as u32)
            } else if picture < 0 {
                Redraw::Menu
            } else {
                Redraw::Clear
            };
            assert_eq!(redraw(r), expected);
            r.set_u32(PHASE, phase::LEAVE);
            if picture <= 0 {
                assert_eq!(redraw(r), Redraw::Clear);
            }
        }
    });
}
