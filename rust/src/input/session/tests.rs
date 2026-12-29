use super::*;
use crate::{input::Actions, records::fixture};
use std::cell::{Cell, RefCell};

fn local() -> Visit {
    Visit {
        active: true,
        direct: true,
        ..Visit::default()
    }
}

#[test]
fn menu_polls_follow_the_four_millisecond_gate_through_wrap() {
    let mut clock = PollClock::new();
    for (time, due) in [
        (0, false),
        (3, false),
        (4, true),
        (7, false),
        (8, true),
        (u32::MAX - 2, true),
        (0, false),
        (1, true),
        (4, false),
        (5, true),
    ] {
        assert_eq!(clock.due(time), due);
    }
}

#[test]
fn pending_play_commands_keep_the_published_pair_and_consume_escape_once() {
    use crate::input::{
        desktop::Desktop,
        edges::Key,
        keyboard, published,
        scan::{Modifiers, Scan},
    };

    struct Pad(Cell<Option<Sample>>);
    impl Session for Pad {
        fn actions(&self, sample: Sample) -> u32 {
            assert_eq!(self.0.replace(Some(sample)), None);
            published::HEAVY
        }
        fn record(&self) -> bool {
            panic!("a pending command cannot enter the recording")
        }
        fn arm_camera(&self, _: bool) {
            panic!("only the committed pair may arm the camera")
        }
    }

    fixture(0x480000, 0xa0000, |r| {
        r.set_u32(ROLE, u32::MAX);
        r.set_u32(PHASE, PLAY);
        r.set_u32(BUTTONS, 123);
        r.set_u32(BUTTONS + 4, 456);
        r.set_u32(keyboard::TABLE + 4, 38);
        r.set_u32(keyboard::TABLE + 4 * keyboard::ROW_BYTES + 4, 1);
        r.set_u32(
            keyboard::TABLE + (keyboard::ROWS + 8) * keyboard::ROW_BYTES + 4,
            77,
        );
        r.set_u32(0x48afa4, 27);
        let host = Pad(Cell::new(None));
        let read = |d: &mut Desktop, visit: Visit, request| {
            let word = local_word(r, visit, &host, || {
                d.before_sample(visit.live);
                let keys = keyboard::word(r, 0, |key| d.held(key));
                d.after_sample();
                keys
            });
            assert_eq!(host.0.take(), request);
            assert_eq!([r.u32(BUTTONS), r.u32(BUTTONS + 4)], [123, 456]);
            word
        };
        for owner in [0, 1] {
            r.set_local(Some(owner ^ 1), Some(owner));
            let mut visit = local();
            let mut d = Desktop::new();
            d.key(38, true);
            d.key(77, true);
            let held = Actions::FORWARD | published::HEAVY;
            assert_eq!(
                read(&mut d, visit, Some(Sample::First { poll: true })),
                held
            );
            visit.published = true;
            visit.live = true;
            d.pointer(0x201, 0, 0);
            for down in [true, false] {
                d.bind(
                    Key {
                        scan: Scan::ESCAPE,
                        modifiers: Modifiers::default(),
                        from_pad: true,
                        repeat: false,
                        down,
                    },
                    true,
                );
                d.key(27, down);
            }
            assert_eq!(
                read(&mut d, visit, Some(Sample::Play)),
                held | published::GUN | ESCAPE
            );
            assert!(!d.held(27));
            d.pointer(0x202, 0, 0);
            assert_eq!(read(&mut d, visit, Some(Sample::Play)), held);
            visit.direct = false;
            assert_eq!(read(&mut d, visit, None), Actions::FORWARD);
            d.lose_focus();
            assert_eq!(read(&mut d, visit, None), 0);
        }
        r.set_u32(PHASE, BOARD);
        assert_eq!(
            local_word(r, local(), &host, || panic!("board owns input")),
            0
        );
    });
}

#[test]
fn a_new_map_owns_the_direction_before_its_first_world_update() {
    fixture(0x490000, 0x90000, |r| {
        let skipped = || panic!("setup must not run");
        r.set_u32(ROLE, u32::MAX);
        r.set_u32(PHASE, PLAY);
        r.set_u8(MENU_ACTIVE, 1);
        r.set_u32(MENU_CARD, 13);
        let mut v = Visit {
            direct: true,
            cursor: true,
            ..Visit::default()
        };
        assert_eq!(v.mode(r, skipped), Mode::Loading);
        v.playback = true;
        assert_eq!(v.mode(r, skipped), Mode::Off);
        v.playback = false;
        v.active = true;
        assert_eq!(v.mode(r, skipped), Mode::Loading);
        v.published = true;
        assert_eq!(v.mode(r, skipped), Mode::Play);
        v.live = true;
        assert_eq!(v.mode(r, || true), Mode::Setup);
        assert_eq!(v.mode(r, || false), Mode::Menu);
        v.cursor = false;
        assert_eq!(v.mode(r, skipped), Mode::Play);
        r.set_u32(PHASE, BOARD);
        assert_eq!(v.mode(r, skipped), Mode::Results);
        v.direct = false;
        assert_eq!(v.mode(r, skipped), Mode::Results);
        r.set_u8(SAVE_MODE, 1);
        assert_eq!(v.mode(r, skipped), Mode::Play);
        v.cursor = true;
        assert_eq!(
            v.mode(r, || {
                r.set_u8(SAVE_MODE, ASSAULT);
                false
            }),
            Mode::Results
        );
        v.leaving = true;
        assert_eq!(v.mode(r, || false), Mode::Menu);
        v.leaving = false;
        r.set_u32(ROLE, 0);
        assert_eq!(v.mode(r, || false), Mode::Menu);
    });
}

struct Host<'a> {
    r: Records<'a>,
    requests: RefCell<Vec<Sample>>,
    words: Cell<Option<(u32, u32)>>,
    arm: Cell<Option<bool>>,
    viewer: bool,
    replace: bool,
}
impl Session for Host<'_> {
    fn actions(&self, sample: Sample) -> u32 {
        assert_eq!(self.words.get(), None);
        self.requests.borrow_mut().push(sample);
        self.r.set_u32(BUTTONS, Actions::LEFT);
        Actions::FORWARD
    }
    fn record(&self) -> bool {
        assert_eq!(self.arm.get(), None);
        assert_eq!(
            self.words
                .replace(Some((self.r.u32(BUTTONS), self.r.u32(BUTTONS + 4)))),
            None
        );
        if self.replace {
            self.r.set_u32(BUTTONS, ESCAPE);
        }
        !self.viewer
    }
    fn arm_camera(&self, enable: bool) {
        assert!(self.words.get().is_some());
        assert_eq!(self.arm.replace(Some(enable)), None);
    }
}

#[test]
fn controller_precedes_recording_and_camera_uses_the_final_pair() {
    fixture(0x490000, 0x90000, |r| {
        r.set_u32(ROLE, u32::MAX);
        let fresh = local();
        let live = Visit {
            live: true,
            ..fresh
        };
        for (v, phase, split, replace, expected, arm) in [
            (
                fresh,
                PLAY,
                false,
                false,
                Some(Sample::First { poll: true }),
                Some(false),
            ),
            (
                live,
                PLAY,
                true,
                false,
                Some(Sample::First { poll: false }),
                Some(true),
            ),
            (
                Visit {
                    published: true,
                    ..fresh
                },
                PLAY,
                false,
                true,
                Some(Sample::Play),
                Some(true),
            ),
            (live, BOARD, true, false, Some(Sample::Results), Some(false)),
            (fresh, BOARD, true, false, None, Some(false)),
            (
                Visit {
                    leaving: true,
                    ..live
                },
                PLAY,
                true,
                false,
                None,
                Some(true),
            ),
            (
                Visit {
                    direct: false,
                    ..live
                },
                PLAY,
                false,
                false,
                None,
                Some(false),
            ),
            (
                Visit {
                    playback: true,
                    ..live
                },
                PLAY,
                true,
                true,
                None,
                None,
            ),
        ] {
            r.set_u32(PHASE, phase);
            r.set_u8(SPLIT, split.into());
            r.set_u32(BUTTONS, Actions::RIGHT);
            r.set_u32(BUTTONS + 4, ESCAPE);
            let host = Host {
                r,
                requests: RefCell::default(),
                words: Cell::new(None),
                arm: Cell::new(None),
                viewer: v.playback,
                replace,
            };
            publish(r, v, &host);
            let first = if expected.is_some() {
                Actions::LEFT | Actions::FORWARD
            } else {
                Actions::RIGHT
            };
            assert_eq!(
                host.requests.take(),
                expected.into_iter().collect::<Vec<_>>()
            );
            assert_eq!(host.words.get(), Some((first, ESCAPE)));
            assert_eq!(host.arm.get(), arm);
        }
    });
}

#[test]
fn primary_keys_and_pad_follow_one_pilot_from_loading_to_results() {
    use crate::input::{desktop::Desktop, keyboard, published};
    struct Device<'a> {
        r: Records<'a>,
        pad: Cell<u32>,
        requests: RefCell<Vec<Sample>>,
        pairs: RefCell<Vec<[u32; 2]>>,
        armed: Cell<bool>,
        playback: Cell<bool>,
    }
    impl Session for Device<'_> {
        fn actions(&self, sample: Sample) -> u32 {
            self.requests.borrow_mut().push(sample);
            self.pad.get()
        }
        fn record(&self) -> bool {
            self.pairs
                .borrow_mut()
                .push([self.r.u32(BUTTONS), self.r.u32(BUTTONS + 4)]);
            if self.playback.get() {
                self.r.set_u32(BUTTONS, Actions::CAMERA);
                self.r.set_u32(BUTTONS + 4, Actions::MAP);
                return false;
            }
            true
        }
        fn arm_camera(&self, enable: bool) {
            assert!(!self.playback.get());
            self.armed.set(enable);
        }
    }
    fixture(0x480000, 0xa0000, |r| {
        r.set_u32(ROLE, u32::MAX);
        r.set_u8(SPLIT, 1);
        // Different keys in each table plus shared Escape.
        r.set_u32(keyboard::TABLE + 4, 38);
        r.set_u32(keyboard::TABLE + 4 * keyboard::ROW_BYTES + 4, 90);
        r.set_u32(
            keyboard::TABLE + (keyboard::ROWS + 8) * keyboard::ROW_BYTES + 4,
            77,
        );
        r.set_u32(0x48afa4, 27);
        let host = Device {
            r,
            pad: Cell::new(0),
            requests: RefCell::default(),
            pairs: RefCell::default(),
            armed: Cell::new(false),
            playback: Cell::new(false),
        };
        let mut keys = Desktop::new();
        let words = || [r.u32(BUTTONS), r.u32(BUTTONS + 4)];
        for owner in [1, 0] {
            let pair = |word| if owner == 1 { [0, word] } else { [word, 0] };
            r.set_local(Some(owner ^ 1), Some(owner));
            r.set_u32(PHASE, PLAY);
            let mut visit = local();
            assert_eq!(visit.mode(r, || false), Mode::Loading);
            keys.key(38, true);
            keys.key(77, true);
            host.pad.set(Actions::TURN_LEFT);
            keys.sample(r);
            publish(r, visit, &host);
            assert_eq!(words(), pair(Actions::FORWARD | Actions::TURN_LEFT));
            assert_eq!(host.requests.take(), [Sample::First { poll: true }]);
            assert_eq!(host.pairs.take(), [words()]);
            visit.published = true;
            assert_eq!(visit.mode(r, || false), Mode::Play);
            visit.live = true;
            keys.key(90, true);
            keys.key(27, true);
            host.pad.set(published::HEAVY);
            keys.sample(r);
            publish(r, visit, &host);
            assert_eq!(
                words(),
                pair(Actions::FORWARD | published::GUN | published::HEAVY | ESCAPE)
            );
            assert_eq!(host.requests.take(), [Sample::Play]);
            assert!(host.armed.get());
            keys.key(90, false);
            keys.key(27, false);
            keys.key(38, false);
            host.pad.set(0);
            keys.sample(r);
            publish(r, visit, &host);
            assert_eq!(words(), [0, 0]);
            assert!(!host.armed.get());
            r.set_u32(PHASE, BOARD);
            assert_eq!(visit.mode(r, || false), Mode::Results);
            host.pad.set(Actions::CAMERA);
            keys.sample(r);
            publish(r, visit, &host);
            assert_eq!(words(), pair(Actions::CAMERA));
            assert_eq!(host.requests.take(), [Sample::Play, Sample::Results]);
            // A fixed-key controller reaches the same destination without
            // also publishing direct actions.
            visit.direct = false;
            r.set_u32(PHASE, PLAY);
            keys.key(90, true);
            keys.sample(r);
            publish(r, visit, &host);
            assert_eq!(words(), pair(published::GUN));
            visit.direct = true;
            visit.playback = true;
            host.playback.set(true);
            keys.sample(r);
            publish(r, visit, &host);
            assert_eq!(words(), [Actions::CAMERA, Actions::MAP]);
            assert!(host.requests.take().is_empty());
            assert_eq!(
                host.pairs.take().last(),
                Some(&[published::GUN, Actions::MAP])
            );
            host.playback.set(false);
            keys.key(90, false);
        }
        r.set_local(Some(1), None);
        keys.sample(r);
        publish(r, local(), &host);
        assert_eq!(words(), [Actions::CAMERA, Actions::MAP]);
    })
}
