use super::*;
use crate::records::fixture;

#[test]
fn initial_name_is_short_and_saved_software_is_read_as_one_byte() {
    fixture(0x480000, 0xb0000, |r| {
        let mut state = Settings::new();
        assert_eq!(state.levels, [63; 3]);
        assert!(!state.saved && !state.recovering);
        r.write_bytes(DEFAULT_NAME, b"PC PLAYER");
        r.write_bytes(PERSON, &[0x91; 16]);
        state.load(r);
        assert_eq!(r.u8(PERSON + 8), b'R');
        assert_eq!(r.u8(PERSON + 9), 0x91);
        assert_eq!(r.u32(REQUEST), 4);
        r.set_u32(RENDERER, 0xffaa5517);
        r.set_u32(REQUEST, 0x12345678);
        r.set_u8(DESATURATE, 1);
        r.set_u8(FULL, 2);
        r.set_u8(DEBUG_TEXT, 3);
        r.set_u8(PROCESSOR, 4);
        let name = core::array::from_fn::<_, 16, _>(|i| 0x80 + i as u8);
        r.write_bytes(PERSON, &name);
        state.save(r);
        assert_eq!(state.preferences.software, 0xffaa5517);
        r.clear(PERSON, 16);
        state.load(r);
        assert_eq!(r.u32(RENDERER), 0x17);
        assert_eq!(r.u32(REQUEST), 0x12345678);
        assert_eq!(
            [
                r.u8(DESATURATE),
                r.u8(FULL),
                r.u8(DEBUG_TEXT),
                r.u8(PROCESSOR)
            ],
            [1, 2, 3, 4]
        );
        let mut actual = [0; 16];
        r.read_bytes(PERSON, &mut actual);
        assert_eq!(actual, name);
    });
}

#[test]
fn new_game_preserves_opaque_progress_and_applies_levels_before_color() {
    fixture(0x480000, 0xb0000, |r| {
        r.write_bytes(PROGRESS, &[0xed; 68]);
        r.set_u32(menu::ACTION, 27);
        reset_progress(r, None, |_| panic!());
        let mut p = [0; 68];
        r.read_bytes(PROGRESS, &mut p);
        assert_eq!(p[..4], [1, 0, 0, 1]);
        assert_eq!(p[4..19], [0; 15]);
        assert_eq!(p[19..28], [1, 1, 1, 0, 0, 16, 16, 32, 32]);
        assert_eq!(p[28..36], [0xed; 8]);
        assert_eq!(p[36], 0);
        assert_eq!(p[37..], [0xed; 31]);
        assert_eq!(r.u32(menu::ACTION), 0);
        assert_eq!(r.u32(PLAYER_COUNT), 1);
        reset_progress(r, Some([3, 5, 7]), |levels| {
            assert_eq!(levels, [3, 5, 7]);
            assert_eq!(r.u8(menu::SAVE_EFFECTS), 3);
            assert_eq!(r.u8(menu::SAVE_MUSIC), 5);
            assert_eq!(r.u8(PROGRESS + 39), 7);
            assert_eq!(r.u8(PROGRESS + 40), 0xed);
            r.set_u8(DESATURATE, 1);
        });
        assert_eq!(r.u8(PROGRESS + 40), 1);
    });
}

#[test]
fn shared_path_accepts_previous_output_and_clears_an_oversize_name() {
    fixture(0x480000, 0xb0000, |r| {
        let mut buffer = [0; 264];
        for (dir, expected) in [
            (Directory::Game, br"C:\\x".as_slice()),
            (Directory::Missions, br"C:\\Missions\x"),
            (Directory::Movies, br"C:\\Movies\x"),
            (Directory::MediaMissions, br".\\FCopLAPD\Missions\x"),
            (Directory::MediaVideo, br".\\Video\x"),
        ] {
            assert!(dir.path(c"x", &mut buffer[..expected.len()]).is_none());
            assert_eq!(dir.path(c"x", &mut buffer).unwrap().to_bytes(), expected);
        }
        r.write_bytes(SCRATCH, b"x\0");
        assert_eq!(Directory::Game.data(r, SCRATCH), SCRATCH);
        let mut path = [0; 6];
        r.read_bytes(SCRATCH, &mut path);
        assert_eq!(&path, b"C:\\\\x\0");
        r.write_bytes(SCRATCH, &[1; 264]);
        Directory::Missions.data(r, SCRATCH);
        assert_eq!(r.u8(SCRATCH), 0);
    });
}
