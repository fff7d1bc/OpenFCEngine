use super::*;
use crate::records::fixture;

#[test]
fn long_custom_names_leave_room_for_the_level_or_both_seats() {
    for name in [
        "LONG NAME ON A COMMUNITY MAP WITH A VERSION",
        "ÉÉÉÉÉÉÉÉÉÉÉÉÉÉÉÉÉÉÉÉÉÉÉÉ",
    ] {
        for (level, end) in [(Some(10), "  SKY CAPTAIN LEVEL 10"), (None, "  2 PLAYER")] {
            let title = custom_title(name, level);
            let label = title.as_c_str().to_str().unwrap();
            assert!(label.starts_with("CUSTOM  ") && label.ends_with(end));
        }
    }
    assert_eq!(
        custom_title("DEMO", Some(3)).as_c_str(),
        c"CUSTOM  DEMO  SKY CAPTAIN LEVEL 3"
    );
}

#[test]
fn confirmation_only_replaces_progress_after_manual_acceptance() {
    for quit in [true, false] {
        assert_eq!(accepted(quit, true, || panic!("no automated dialog")), quit);
        for selection in -1..=1 {
            assert_eq!(accepted(quit, false, || selection == 0), selection == 0);
        }
    }
}

#[test]
fn unlock_keeps_gear_and_clamps_only_invalid_indices() {
    let mut stock = [0; 68];
    stock[0..2].copy_from_slice(&[6, 0xff]);
    stock[13..15].copy_from_slice(&[9, 10]);
    stock[19] = 1;
    stock[24..28].copy_from_slice(&[16, 19, 35, 34]);
    stock[37..39].copy_from_slice(&[0x13, 0x21]);
    assert!(!all_options(&stock));
    unlock(&mut stock);
    assert!(progress::supported(&stock) && all_options(&stock));
    assert_eq!(&stock[..4], &[0, 0, 8, 0]);
    assert_eq!(&stock[13..15], &[9, 0]);
    assert_eq!(&stock[24..28], &[16, 19, 35, 34]);
    assert_eq!(&stock[36..39], &[1, 0x13, 0x21]);
    for i in [2].into_iter().chain(4..13) {
        let mut trial = stock;
        trial[i] = 0;
        assert!(!all_options(&trial));
    }
}

#[test]
fn borrowed_slot_changes_only_rank_difficulty_and_rewards() {
    for slot in 0..6 {
        let mut trial = core::array::from_fn(|i| (i + 42) as u8);
        prepare(&mut trial, slot);
        for (i, value) in trial.into_iter().enumerate() {
            let expected = match i {
                0 => slot,
                4..=6 => 1,
                _ if i == 7 + slot => 10,
                _ if i == 13 + slot => 0,
                _ => i + 42,
            };
            assert_eq!(value as usize, expected);
        }
    }
    assert!(blocked(0x488630, true));
    assert!(blocked(0x488630 + 6 * 44, true));
    assert!(!blocked(0x488630 + 6 * 44 + 1, false));
    assert!(blocked(0x4877a8 + 11 * 44, false));
    assert!(!blocked(0x4877a8 + 11 * 44, true));
}

#[test]
fn custom_save_and_return_restore_choices_into_the_current_session() {
    fixture(0x480000, 0xb0000, |r| {
        let session = 0x500000;
        r.set_u32(SESSION, session);
        let mut original = core::array::from_fn(|i| i as u8);
        original[3] = 0;
        original[19] = 1;
        r.write_bytes(PROGRESS, &original);
        let mut setup = Setup::new();
        setup.select(r, true);
        assert!(setup.developer_store());
        assert_eq!([r.u8(FUSION), r.u8(PLASMA)], [0, 0]);
        r.set_u8(FUSION, 1);
        for word in 0..48 {
            r.set_u32(session + 4 * word, word + 77);
        }
        setup.capture(r, session);
        setup.enter(r);
        assert_eq!([r.u8(FUSION), r.u8(PLASMA)], [1, 1]);
        assert!(!setup.assisted && setup.developer_store());
        r.set_u8(PROGRESS + 17, 7);
        assert_eq!(result(r), Some(8));
        assert_eq!(r.u32(session + 76), 7);
        r.set_u8(PROGRESS + 19, 2);
        assert_eq!(result(r), None);
        r.set_u8(PROGRESS + 37, 61);
        r.set_u8(PROGRESS + 38, 42);
        r.set_u8(PROGRESS + 39, 3);
        original[37..39].copy_from_slice(&[61, 42]);
        assert_eq!(setup.original(r), Some(original));
        let next = session + 0x100;
        r.set_u32(SESSION, next);
        assert!(setup.restore(r));
        assert_eq!(progress(r), original);
        assert!(setup.assisted);
        assert_eq!([r.u8(FUSION), r.u8(PLASMA)], [1, 0]);
        for word in [19, 25, 26, 27, 28, 38, 40, 41, 42, 43] {
            assert_eq!(r.u32(next + 4 * word), word + 77);
        }
        for word in 35..38 {
            assert_eq!(r.u32(next + 4 * word), word - 31);
        }
        assert!(!setup.restore(r));
        assert!(setup.original(r).is_none());
        unlock(&mut original);
        r.write_bytes(PROGRESS, &original);
        setup.select(r, true);
        assert_eq!([r.u8(FUSION), r.u8(PLASMA)], [1, 1]);
        setup.select(r, false);
        assert_eq!([r.u8(FUSION), r.u8(PLASMA)], [0, 0]);
    });
}
