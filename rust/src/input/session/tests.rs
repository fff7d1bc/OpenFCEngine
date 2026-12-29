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
