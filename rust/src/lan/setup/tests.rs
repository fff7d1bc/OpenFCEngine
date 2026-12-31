use super::*;
use crate::{
    defaults, frontend,
    mainmenu::layout,
    menu::{Front, Menu, Request},
    mission::{loadout::PA_SHELF, phase::LOADOUT},
    observation::start::CARRY,
    records::{fixture, storage::WORLD},
};

const SESSION_ONE: u32 = 0x500000;

fn with_menu<T>(f: impl FnOnce(Records<'_>, &mut Setup) -> T) -> T {
    fixture(WORLD, 0xb0000, |r| {
        let mut page = [0; defaults::PAGE];
        defaults::World::new(&mut page).initialize();
        r.write_bytes(WORLD, &page);
        r.set_u32(SESSION, SESSION_ONE);
        startup::defaults(r);
        crate::config::reset_progress(r, None, |_| {});
        r.set_u32(layout::PAGE_LAYOUT, layout::CW_SOLO);
        f(r, &mut Setup::new())
    })
}

#[test]
fn lan_accepts_every_menu_weapon_even_when_locally_hidden() {
    with_menu(|r, _| {
        assert_eq!(Kit::from_rows([0; 3], 1), Ok(Kit::default()));
        assert_eq!(Kit::from_rows([1, 2, 1], 0).unwrap().weapons, [2, 19, 34]);
        // This is the displayed order, independent of the live menu table.
        let expected = [[0, 2, 1, 3, 5], [16, 18, 19, 20, 21], [32, 34, 33, 35, 36]];
        for (group, displayed) in expected.into_iter().enumerate() {
            for id in 0..=u8::MAX {
                let mut kit = Kit::default();
                kit.weapons[group] = id;
                let row = displayed.iter().position(|&n| n == id);
                assert_eq!(kit.valid(), row.is_some(), "group={group} id={id}");
                if let Some(i) = row {
                    assert_eq!(
                        r.u8(PA_SHELF + (5 * group + i) as u32) != 0,
                        !matches!(id, 20 | 33)
                    );
                    let mut rows = [0; 3];
                    rows[group] = i as u8;
                    assert_eq!(kit.rows(), Ok(rows));
                    assert_eq!(Kit::from_rows(rows, 1), Ok(kit));
                }
            }
        }
        assert!(Kit::from_rows([0, 5, 0], 1).is_err());
        assert!(Kit::from_rows([0; 3], 3).is_err());
        for map in 0..=u8::MAX {
            let settings = Settings {
                map,
                ..Settings::default()
            };
            assert_eq!(settings.valid(), map < 6);
        }
    });
}

// Use the original menu selectors. The fixture has no display or dialogs.
struct Host;
impl Front for Host {
    fn image(&self, _: Records<'_>, id: u32) -> u32 {
        id
    }
    fn draw(&self, _: Records<'_>, _: u32, _: [i32; 2]) {}
    fn return_to_menu(&self) {}
    fn sound(&self, _: u32) {}
    fn blocked(&self, _: u32) -> bool {
        false
    }
    fn confirm(&self, _: Records<'_>, _: bool) -> bool {
        unreachable!()
    }
    fn slots(&self, _: Records<'_>, _: bool) -> bool {
        unreachable!()
    }
    fn custom_cycle(&self, _: Records<'_>) -> bool {
        unreachable!()
    }
    fn open(&self, _: Records<'_>, _: Request) {
        unreachable!()
    }
}

fn session(r: Records<'_>) -> [u8; SESSION_BYTES] {
    let mut bytes = [0; SESSION_BYTES];
    r.read_bytes(r.u32(SESSION), &mut bytes);
    bytes
}

#[test]
fn different_histories_share_a_clean_start_then_recover_their_own_menu() {
    let play = |developer: bool| {
        with_menu(|r, setup| {
            let menu = Menu::new(r, &Host);
            let mut local = frontend::progress(r);
            if developer {
                frontend::unlock(&mut local);
                local[progress::MISSION] = 7;
                local[progress::LEVEL + 2] = 8;
            } else {
                local[progress::MODE] = 0;
                local[progress::PA] = 3;
            }
            local[28] = if developer { 20 } else { 77 };
            local[37] = if developer { 42 } else { 33 };
            r.write_bytes(PROGRESS, &local);
            setup.select(r, developer);
            menu.restore();
            // A player toggle and a kit change can precede progress publication.
            r.set_u32(PLAYER_COUNT, 2);
            r.set_u32(SESSION_ONE + LOADOUT, 3);
            local[progress::PLAYERS] = 2;
            local[progress::GUN] = 3;
            let old = if developer { 71 } else { 3 };
            r.set_u32(SESSION_ONE + VISIT_LEVEL, old);
            r.set_u32(SESSION_ONE + RESULT_A, old);
            for offset in [100, 104, 108, 116, 124, 132, 160, 176, 224] {
                r.set_u32(SESSION_ONE + offset, old);
            }
            r.set_u32(SESSION_ONE + REFERENCES, 0xdead_beef);
            r.set_u32(SESSION_ONE + 84, 0xdead_beef);
            let settings = Settings {
                map: 5,
                kits: [
                    Kit::from_rows([3, 2, 3], 0).unwrap(),
                    Kit::from_rows([1, 1, 1], 2).unwrap(),
                ],
                ..Settings::default()
            };
            r.set_u32(BUTTONS, 1 << 16);
            r.set_u32(BUTTONS + 4, 1 << 16);
            let draft = Draft::enter(r, setup, settings).unwrap();
            assert_eq!([r.u32(BUTTONS), r.u32(BUTTONS + 4)], [0; 2]);
            menu.restore();
            menu.commit_gear(0);
            menu.commit_gear(1);
            assert!(settings.installed(r));
            let mut changed = settings;
            changed.map = 4;
            assert!(!changed.installed(r));
            for seat in 0..2 {
                let mut changed = settings;
                changed.kits[seat].difficulty = 1;
                assert!(!changed.installed(r));
                for group in 0..3 {
                    let mut changed = settings;
                    changed.kits[seat].weapons[group] = Kit::default().weapons[group];
                    assert!(!changed.installed(r));
                }
            }
            assert_eq!(r.u32(layout::PAGE_LAYOUT), layout::PA_TWO);
            assert_eq!(layout::caption(r, 0, 6), Some(c"HARD"));
            assert_eq!(layout::caption(r, 1, 6), Some(c"EASY"));
            assert_eq!(VISIT_OPTIONS.map(|at| r.u32(SESSION_ONE + at)), [0, 2]);
            assert!(!setup.assisted);
            assert_eq!([r.u8(FUSION), r.u8(PLASMA)], [0, 0]);
            let p = start::snapshot(r, false);
            assert!(progress::supported(&p));
            assert_eq!(&p[..4], &[5, 0, 0, 0]);
            assert_eq!(&p[4..19], &[0; 15]);
            assert_eq!(&p[19..28], &[2, 0, 2, 3, 2, 19, 18, 35, 34]);
            assert_eq!(p[progress::COMPLETE], 0);
            assert_eq!(p[37], local[37]);
            assert_eq!(CARRY.map(|word| r.u32(SESSION_ONE + word * 4)), [0; 8]);
            for offset in [
                RESULT_A,
                RESULT_B,
                VISIT_LEVEL,
                116,
                124,
                132,
                176,
                224,
                REFERENCES,
            ] {
                assert_eq!(r.u32(SESSION_ONE + offset), 0);
            }
            let start = (p[..=progress::COMPLETE].to_vec(), session(r));
            crate::mission::flow::reset(r);
            assert_eq!(r.u32(PLAYER_COUNT), 0);
            assert!(settings.installed(r));

            // Restoration uses the current allocation even after a replacement.
            let next = SESSION_ONE + 0x100;
            r.set_u32(SESSION, next);
            r.write_bytes(next, &[0xff; SESSION_BYTES]);
            r.set_u8(menu::SAVE_MUSIC, 27);
            r.set_u32(BUTTONS, u32::MAX);
            r.set_u32(BUTTONS + 4, u32::MAX);
            draft.restore(r, setup);
            assert_eq!([r.u32(BUTTONS), r.u32(BUTTONS + 4)], [0; 2]);
            menu.restore_progress();
            local[38] = 27;
            assert_eq!(frontend::progress(r), local);
            assert_eq!(r.u32(PLAYER_COUNT), 2);
            assert_eq!(r.u32(next + LOADOUT), 3);
            assert_eq!(setup.assisted, developer);
            assert_eq!([r.u8(FUSION), r.u8(PLASMA)], [u8::from(developer); 2]);
            for offset in [
                VISIT_LEVEL,
                RESULT_A,
                100,
                104,
                108,
                116,
                124,
                132,
                160,
                176,
                224,
            ] {
                assert_eq!(r.u32(next + offset), old);
            }
            assert_eq!(r.u32(next + REFERENCES), 0);
            assert_eq!(r.u32(next + 84), 0x48c95c);
            start
        })
    };
    assert_eq!(play(false), play(true));
}

#[test]
fn local_custom_gear_and_original_slot_survive_a_lan_match() {
    with_menu(|r, setup| {
        let before = (frontend::progress(r), session(r));
        let mut invalid = Settings::default();
        invalid.kits[1].difficulty = 3;
        assert!(matches!(
            Draft::enter(r, setup, invalid),
            Err(Failure::Invalid)
        ));
        assert_eq!((frontend::progress(r), session(r)), before);
        setup.capture(r, SESSION_ONE);
        setup.enter(r);
        let menu = Menu::new(r, &Host);
        r.set_u8(PROGRESS + (progress::LEVEL + progress::CUSTOM) as u32, 8);
        menu.restore();
        let custom = start::snapshot(r, false);
        assert!(matches!(
            Draft::enter(r, setup, invalid),
            Err(Failure::Invalid)
        ));
        assert_eq!(setup.original(r), Some(before.0));
        let network = Draft::enter(r, setup, Settings::default()).unwrap();
        assert_eq!(setup.original(r), None);
        menu.restore();
        network.restore(r, setup);
        menu.restore();
        assert_eq!(start::snapshot(r, false), custom);
        assert_eq!(setup.original(r), Some(before.0));
        assert_eq!([r.u8(FUSION), r.u8(PLASMA)], [1, 1]);
        assert!(setup.restore(r));
        assert_eq!(frontend::progress(r), before.0);
    });
}

#[test]
fn admission_rechecks_the_exact_content_and_source_even_if_stock_and_custom_match() {
    let mp = stock::digest(b"Mp").unwrap();
    let sha = mp.to_str().unwrap();
    let other = stock::digest(b"Conft").unwrap().to_str().unwrap();
    let stock = Settings {
        map: progress::CUSTOM as u8,
        ..Settings::default()
    };
    let tagged = Settings {
        custom: Digest::from_c_str(mp),
        ..stock
    };
    for (settings, custom) in [(Some(stock), false), (Some(tagged), true), (None, false)] {
        assert!(accepts_archive(settings, "Mp", sha, custom, false));
        assert!(!accepts_archive(settings, "Mp", sha, !custom, false));
        assert!(!accepts_archive(settings, "Mp", sha, custom, true));
        assert!(!accepts_archive(settings, "Mp", other, custom, false));
        assert!(!accepts_archive(settings, "Mp", "unknown", custom, false));
        assert!(!accepts_archive(settings, "Conft", sha, custom, false));
    }
    let mut invalid = tagged;
    invalid.map = 1;
    assert!(!invalid.valid());
    invalid.map = progress::CUSTOM as u8;
    invalid.custom.as_mut().unwrap().0[64] = b'0';
    assert!(!invalid.valid());
}

#[test]
fn custom_lan_draft_installs_and_restores_both_pilots() {
    with_menu(|r, setup| {
        let menu = Menu::new(r, &Host);
        menu.restore();
        let before = start::snapshot(r, false);
        let settings = Settings {
            map: progress::CUSTOM as u8,
            custom: Digest::from_c_str(stock::digest(b"Conft").unwrap()),
            kits: [
                Kit::from_rows([4, 3, 2], 1).unwrap(),
                Kit::from_rows([0, 4, 4], 1).unwrap(),
            ],
        };
        let saved = Draft::enter(r, setup, settings).unwrap();
        menu.restore();
        menu.commit_gear(0);
        menu.commit_gear(1);
        assert!(settings.installed(r));
        let active = start::snapshot(r, false);
        assert!(progress::custom_source(&active, "Mp"));
        assert_eq!(
            &active[progress::PLAYERS..28],
            &[2, 1, 1, 5, 0, 20, 21, 33, 36]
        );
        saved.restore(r, setup);
        menu.restore_progress();
        assert_eq!(start::snapshot(r, false), before);
    });
}

#[test]
fn lan_loadouts_survive_launch_and_replay_without_granting_local_rewards() {
    with_menu(|r, setup| {
        let menu = Menu::new(r, &Host);
        menu.restore();
        let local = start::snapshot(r, false);
        let settings = Settings {
            kits: [
                Kit::from_rows([4, 3, 2], 1).unwrap(),
                Kit::from_rows([0, 4, 4], 1).unwrap(),
            ],
            ..Settings::default()
        };
        let draft = Draft::enter(r, setup, settings).unwrap();
        menu.restore();
        menu.commit_gear(0);
        menu.commit_gear(1);
        assert!(settings.installed(r));
        assert!(!setup.assisted);
        let mut tape = crate::replay::Recording::empty();
        tape.progress = start::snapshot(r, false);
        assert!(progress::supported(&tape.progress));
        assert_eq!(&tape.progress[4..7], &[0; 3]);
        assert_eq!(&tape.progress[20..28], &[1, 1, 5, 0, 20, 21, 33, 36]);

        draft.restore(r, setup);
        menu.restore_progress();
        assert_eq!(start::snapshot(r, false), local);

        start::restore(r, &tape);
        menu.restore();
        assert_eq!(loadout::weapons(r, SESSION_ONE, 0), [5, 20, 33]);
        assert_eq!(loadout::weapons(r, SESSION_ONE, 1), [0, 21, 36]);
        assert_eq!(start::snapshot(r, false), tape.progress);
        assert_eq!([r.u8(FUSION), r.u8(PLASMA)], [0, 0]);
    });
}

#[test]
fn custom_loadout_round_trips_through_replay_and_restores_the_local_menu() {
    with_menu(|r, setup| {
        let menu = Menu::new(r, &Host);
        let mut local = frontend::progress(r);
        local[progress::MODE] = 0;
        local[progress::PLAYERS] = 1;
        local[20..28].copy_from_slice(&[0, 2, 2, 1, 18, 19, 34, 35]);
        r.write_bytes(PROGRESS, &local);
        setup.select(r, false);
        menu.restore();
        r.set_u32(SESSION_ONE + 152, 2);
        setup.capture(r, SESSION_ONE);
        setup.enter(r);

        let mut tape = crate::replay::Recording::empty();
        tape.custom = 1;
        tape.progress = frontend::progress(r);
        // Saves alternate seats within a group. A custom mission may pick
        // reward weapons and both hidden rows for a solo recording.
        tape.progress[20..28].copy_from_slice(&[3, 1, 5, 0, 20, 16, 33, 32]);
        assert!(progress::supported(&tape.progress));
        r.set_u8(FUSION, 0);
        r.set_u8(PLASMA, 0);
        start::restore(r, &tape);
        menu.restore();
        assert_eq!([r.u8(FUSION), r.u8(PLASMA)], [1, 1]);
        assert_eq!(layout::caption(r, 0, 1), Some(c"FUSION TORPEDO"));
        assert_eq!(layout::caption(r, 0, 2), Some(c"PLASMA FLARE"));
        let live = || [40, 44, 48, 52, 56, 60].map(|at| r.u32(SESSION_ONE + at));
        assert_eq!(live(), [5, 20, 33, 0, 16, 32]);
        assert_eq!(start::snapshot(r, false), tape.progress);

        assert!(setup.restore(r));
        menu.restore();
        assert_eq!(live(), [2, 18, 34, 1, 19, 35]);
        assert_eq!([r.u32(SESSION_ONE + 8), r.u32(SESSION_ONE + 152)], [0, 2]);
        assert_eq!([r.u8(FUSION), r.u8(PLASMA)], [0, 0]);
        assert_eq!(start::snapshot(r, false), local);
    });
}
