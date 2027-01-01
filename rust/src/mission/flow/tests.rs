use super::*;
use crate::{camera::GUIDE, records::fixture};
use core::cell::{Cell, RefCell};

#[test]
fn results_preserve_unrecognized_status_words_for_diagnostics() {
    fixture(0x490000, 0x90000, |r| {
        assert_eq!(status(r), None);
        r.set_u32(SESSION, SESSION_A);
        for (raw, expected) in [
            (0, Status::Success),
            (1, Status::Defeat),
            (2, Status::Retry),
            (3, Status::Leave),
            (u32::MAX, Status::Other),
        ] {
            r.set_u32(SESSION_A + STATUS, raw);
            assert_eq!(status(r), Some((raw, expected)));
        }
    });
}

const SESSION_A: u32 = 0x491000;
const PILOT: u32 = 0x492000;
const OTHER: u32 = 0x493000;
const BODY: u32 = 0x494000;
const DATA: u32 = 0x495000;

fn visit(body: impl FnOnce(Records<'_>)) {
    fixture(0x490000, 0x90000, |r| {
        r.set_u32(SESSION, SESSION_A);
        r.set_player(0, PILOT);
        r.set_u32(PILOT + pilots::BLOCK, DATA);
        body(r)
    })
}

#[test]
fn reset_only_clears_the_two_halfword_timers_and_menu_latches() {
    visit(|r| {
        r.set_u32(PLAYER_COUNT, 2);
        r.set_u32(CAPTAIN, OTHER);
        for key in [FLASH, EXIT_AGE] {
            r.set_u32(key, u32::MAX);
            r.set_u32(key + 4, 0xabba);
        }
        reset(r);
        assert_eq!(
            (r.u32(PHASE), r.u32(PLAYER_COUNT), r.u32(CAPTAIN)),
            (OPEN, 0, 0)
        );
        assert_eq!(r.u32(SESSION_A + STATUS), 4);
        for key in [FLASH, EXIT_AGE] {
            assert_eq!(r.u32(key), 0);
            assert_eq!(r.u32(key + 4), 0xabba);
        }
        for key in [MENU_KEYS, MENU_KEYS + 8] {
            assert_eq!((r.u32(key), r.u32(key + 4)), (65536, 2));
        }
    })
}

#[test]
fn progress_wraps_before_scaling() {
    for raw in [
        0,
        1,
        5,
        6,
        1023,
        1024,
        1025,
        0x00ff_ffff,
        0x0147_ae15,
        u32::MAX,
    ] {
        let product = raw.wrapping_mul(200);
        let reference = if product >> 31 == 1 {
            0
        } else {
            (product >> 10).min(200)
        };
        assert_eq!(pixels(raw), reference);
    }
}

struct Samples<'a> {
    values: &'a [u64],
    index: Cell<usize>,
    events: RefCell<String>,
    replay: Cell<bool>,
    map: Option<(u32, u32)>,
    inspect: Option<&'a dyn Fn(usize)>,
}
impl<'a> Samples<'a> {
    fn new(values: &'a [u64]) -> Self {
        Self {
            values,
            index: Cell::new(0),
            events: RefCell::default(),
            replay: Cell::new(false),
            map: None,
            inspect: None,
        }
    }
}

impl frame::Source for &Samples<'_> {
    fn micros(&self) -> u64 {
        self.events.borrow_mut().push('m');
        let index = self.index.get();
        if let Some(inspect) = self.inspect {
            inspect(index);
        }
        self.index.set(index + 1);
        self.values[index]
    }
    fn timed_replay(&self) -> bool {
        self.events.borrow_mut().push('i');
        self.replay.get()
    }
    fn map_clock(&self, live: u32) -> u32 {
        self.events.borrow_mut().push('a');
        let (expected, replay) = self.map.expect("unexpected map adjustment");
        assert_eq!(live, expected);
        replay
    }
    fn wait(&self) {
        self.events.borrow_mut().push('w');
    }
}

fn us(ticks: u32) -> u64 {
    (u64::from(ticks) * 10000).div_ceil(3)
}

#[test]
fn frame_writes_are_visible_at_each_host_sample() {
    visit(|r| {
        let inspect = |sample| match sample {
            1 => {
                // Seek follows the reset. Its callback can change the first step.
                assert_eq!((r.u32(frame::SERIAL), r.u32(DELTA)), (0, 8));
                r.set_u32(DELTA, 10);
            }
            3 => {
                // Real time follows play time. Admission reads the replacement.
                assert_eq!((r.u32(CLOCK), r.u32(frame::REAL_CLOCK)), (110, 0));
                r.set_u32(CLOCK, 5);
            }
            _ => {}
        };
        let values = [0, 0, us(110), us(904)];
        let mut source = Samples::new(&values);
        source.inspect = Some(&inspect);
        let (mut time, _) = frame::Timeline::begin(&source);
        r.set_u32(frame::SERIAL, 123);
        time.start(r);
        time.measure(r);
        assert_eq!(
            (r.u32(CLOCK), r.u32(frame::REAL_CLOCK), r.u32(DELTA)),
            (5, 904, 15)
        );
        assert_eq!(&*source.events.borrow(), "mmmim");
    })
}

#[test]
fn clock_wraps_resamples_and_only_yields_early() {
    visit(|r| {
        let values = [
            0,
            0,
            us(u32::MAX - 1),
            us(901),
            us(4),
            us(902),
            us(5),
            us(903),
            us(6),
            us(904),
            us(7),
            us(905),
        ];
        let source = Samples::new(&values);
        let (mut time, _) = frame::Timeline::begin(&source);
        frame::loading(r);
        assert_eq!(r.u32(DELTA), 8);
        r.set_u32(PLAYER_COUNT, 2);
        time.start(r);
        assert_eq!(r.u32(frame::SERIAL), 0);
        assert_eq!(r.u8(0x511f54), 1);
        frame::next(r);
        assert_eq!(r.u32(frame::SERIAL), 1);
        r.set_u32(CLOCK, u32::MAX);
        time.publish(r, || {}, |_| {}, |_| {}, |_| {});
        time.measure(r);
        assert_eq!(&*source.events.borrow(), "mmmimmimwmimmimmim");
        assert_eq!(
            (r.u32(CLOCK), r.u32(frame::REAL_CLOCK), r.u32(DELTA)),
            (7, 905, 8)
        );
    })
}

#[test]
fn replay_bypasses_wait_and_accounts_the_published_input() {
    visit(|r| {
        let values = [0, 0, us(115), us(123), us(1009), us(1010)];
        let source = Samples::new(&values);
        let (mut time, _) = frame::Timeline::begin(&source);
        time.start(r);
        source.replay.set(true);
        time.measure(r);
        assert_eq!(
            (r.u32(CLOCK), r.u32(frame::REAL_CLOCK), r.u32(DELTA)),
            (115, 123, 8)
        );
        // Replaying the input replaces all three fields before publication.
        r.set_u32(CLOCK, 1000);
        r.set_u32(frame::REAL_CLOCK, 1100);
        r.set_u32(DELTA, 35);
        time.publish(r, || {}, |step| assert_eq!(step, 35), |_| {}, |_| {});
        source.replay.set(false);
        time.measure(r);
        assert_eq!(
            (r.u32(CLOCK), r.u32(frame::REAL_CLOCK), r.u32(DELTA)),
            (1009, 1010, 9)
        );
        assert_eq!(&*source.events.borrow(), "mmmimmim");
    })
}

#[test]
fn map_and_menu_resume_use_different_host_samples() {
    visit(|r| {
        let mut source = Samples::new(&[
            1_000_000, 1_250_000, 1_450_000, 1_680_000, 1_950_000, 1_980_000, 1_990_000, 2_250_000,
            2_280_000,
        ]);
        source.map = Some((69, 777));
        let (mut time, _) = frame::Timeline::begin(&source);
        time.start(r);
        time.pause();
        r.set_u8(FROZEN, 1);
        time.resume_menu(r);
        assert_eq!(r.u32(CLOCK), 129);
        time.resume_map(r);
        assert_eq!(r.u32(CLOCK), 777);
        r.set_u32(CLOCK, 785);
        time.outro_tick(r);
        assert_eq!(r.u32(DELTA), 8);
        r.set_u8(FROZEN, 0);
        time.pause();
        time.resume_menu(r);
        assert_eq!(r.u32(CLOCK), 81);
        r.set_u32(CLOCK, 90);
        time.outro_tick(r);
        assert_eq!(r.u32(DELTA), 9);
        assert_eq!(&*source.events.borrow(), "mmmmmmammm");
    })
}

#[test]
fn retry_or_archive_handover_owns_fresh_origins_and_first_step() {
    visit(|r| {
        let source = Samples::new(&[4, 10, 90]);
        let (mut old, seed) = frame::Timeline::begin(&source);
        assert_eq!(seed, 4);
        old.start(r);
        old.pause();
        r.set_u32(CLOCK, u32::MAX - 40);
        old.publish(r, || {}, |_| {}, |_| {}, |_| {});
        let next = Samples::new(&[1_000_000, 1_250_000, 1_250_000, 1_260_000]);
        let (mut time, seed) = frame::Timeline::begin(&next);
        assert_eq!(seed, 1_000_000);
        frame::loading(r);
        time.start(r);
        time.measure(r);
        assert_eq!(
            (r.u32(CLOCK), r.u32(frame::REAL_CLOCK), r.u32(DELTA)),
            (0, 78, 8)
        );
        assert_eq!(&*source.events.borrow(), "mmm");
        assert_eq!(&*next.events.borrow(), "mmmim");
    })
}

#[test]
fn guide_overrides_before_the_slow_frame_cap() {
    visit(|r| {
        r.set_u32(GUIDE, OTHER);
        for enabled in [0, 1] {
            r.set_u8(OTHER + 284, enabled);
            for steps in 0..=u8::MAX {
                r.set_u8(OTHER + 285, steps);
                let values = [0, us(113), us(901)];
                let source = Samples::new(&values);
                let (mut time, _) = frame::Timeline::begin(&source);
                time.measure(r);
                let expected = if enabled != 0 && steps != 0 {
                    (u32::from(steps) * 5).min(60)
                } else {
                    60
                };
                assert_eq!(r.u32(DELTA), expected);
            }
        }
    })
}

#[test]
fn input_publication_resamples_only_the_live_materials() {
    visit(|r| {
        r.set_u32(CLOCK, 22);
        r.set_u32(DELTA, 0x1000a);
        let source = Samples::new(&[0]);
        let (mut time, _) = frame::Timeline::begin(&source);
        time.publish(
            r,
            || {
                r.set_u32(CLOCK, 210);
                r.set_u32(DELTA, 12);
            },
            |v| {
                assert_eq!(v, 10);
                r.set_u32(DELTA, 13);
            },
            |v| {
                assert_eq!(v, 13);
                r.set_u32(DELTA, 14);
            },
            |v| assert_eq!(v, 14),
        );
        time.outro_tick(r);
        assert_eq!(r.u32(DELTA), 210 - 22);
    })
}

#[test]
fn second_player_can_pause_once_and_modal_result_takes_priority() {
    visit(|r| {
        reset(r);
        r.set_u32(PLAYER_COUNT, 2);
        r.set_player(1, OTHER);
        r.set_u32(OTHER + pilots::BLOCK, BODY);
        r.set_u32(BODY + 48, 65536);
        assert!(wants_pause(r));
        assert!(!wants_pause(r));
        r.set_u32(PAUSED, 1);
        for (frozen, phase, quit, final_phase, sound) in [
            (0, PAUSE, false, BOARD, true),
            (1, PAUSE, false, BOARD, false),
            (0, PAUSE, true, LEAVE, false),
            (0, ALT_RESULT, true, ALT_RESULT, false),
        ] {
            r.set_u8(FROZEN, frozen);
            r.set_u32(PHASE, phase);
            assert_eq!(resume(r, BOARD, quit), sound);
            assert_eq!(r.u32(PHASE), final_phase);
            assert_eq!(r.u32(PAUSED), 1);
        }
    })
}

#[test]
fn countdown_reads_after_service_and_marks_after_sound() {
    visit(|r| {
        r.set_u32(PHASE, PLAY);
        r.set_u32(SESSION_A + MODE, ASSAULT);
        r.set_u32(OTHER + PROXY, BODY);
        r.set_u32(OTHER + 36, 3);
        r.set_u32(BODY + 36, 4);
        r.set_u32(DELTA, 8);
        advance_countdown(r, || r.set_u32(COUNTDOWN, 10), |_| panic!());
        assert_eq!(r.u32(COUNTDOWN), 2);
        advance_countdown(
            r,
            || {},
            |actor| {
                assert_eq!(actor.key(), PILOT);
                assert_eq!(r.u32(COUNTDOWN), u32::MAX);
                r.set_player(0, OTHER);
            },
        );
        assert_eq!(r.u32(PHASE), BOARD);
        assert_eq!(
            (r.u32(PILOT + 36), r.u32(OTHER + 36), r.u32(BODY + 36)),
            (0, 131, 132)
        );
        advance_countdown(r, || panic!(), |_| panic!());
        r.set_u32(PHASE, PLAY);
        r.set_u8(FROZEN, 1);
        advance_countdown(r, || panic!(), |_| panic!());
        r.set_u8(FROZEN, 0);
        r.set_u32(SESSION_A + MODE, 0);
        advance_countdown(r, || r.set_u32(COUNTDOWN, 8), |_| panic!());
        assert_eq!(r.u32(PHASE), RESULT);
    })
}

#[test]
fn each_shortcut_sees_its_listener_and_can_change_the_next_one() {
    const VIEWS: [u32; 2] = [0x496000, 0x497000];
    fixture(0x480000, 0xa0000, |r| {
        for (actor, block, view, yaw) in [
            (PILOT, DATA, VIEWS[0], 123),
            (OTHER, DATA + 1024, VIEWS[1], u32::MAX),
        ] {
            let id = View::create(r, |_| view);
            r.set_u32(actor + pilots::BLOCK, block);
            r.set_u8(block + pilots::CAMERA_ID, id as u8);
            r.set_u32(view + 32, yaw);
        }
        r.set_player(0, PILOT);
        contacts::store_vector(r, PILOT + POSITION, [1, 2, 3]);
        contacts::store_vector(r, BODY + POSITION, [4, 5, 6]);
        let last = Cell::new(None);
        let count = update_listeners(
            r,
            |slot, position, yaw| last.set(Some((slot, position, yaw))),
            |slot| {
                assert_eq!(r.u32(camera::VIEW), VIEWS[slot as usize]);
                if slot == 0 {
                    assert_eq!(last.take(), Some((0, [1, 2, 3], 123)));
                    r.set_player(1, OTHER);
                    r.set_u32(GUIDE, BODY);
                } else {
                    assert_eq!(last.take(), Some((1, [4, 5, 6], u32::MAX)));
                }
            },
        );
        assert_eq!(count, 2);
        assert_eq!(r.u32(camera::VIEW), VIEWS[1]);
        r.clear_player(0);
        assert_eq!(update_listeners(r, |_, _, _| panic!(), |_| panic!()), 0);
    });
}

#[test]
fn shortcut_keeps_accepted_digits_and_resamples_the_slot_between_cues() {
    visit(|r| {
        r.set_u32(INPUT, u32::MAX);
        shortcut(r, 0, Shortcut::Key(3), |_| panic!(), |_, _| panic!());
        let mut events = vec![];
        shortcut(
            r,
            0,
            Shortcut::Key(5),
            |digits| digits == u32::MAX - 1,
            |event, actor| {
                events.push((event, actor));
                r.set_player(0, OTHER);
            },
        );
        assert_eq!(events, [(9, PILOT), (21, OTHER)]);
        assert_eq!(r.u32(INPUT), u32::MAX - 1);
        shortcut(r, 0, Shortcut::Key(5), |_| false, |_, _| panic!());
        assert_eq!(r.u32(INPUT), 0);
    })
}

#[test]
fn shared_keyboard_confirms_once_per_press_and_repeats_until_cleared() {
    use crate::{input::keyboard::Shortcuts, mission::codes};
    visit(|r| {
        r.set_player(1, OTHER);
        let mut keys = Shortcuts::new();
        let mut accepted = vec![];
        let mut cues = vec![];
        // One keyboard supplies both listeners. A held key cannot also
        // enter a digit on the second pilot's turn.
        for key in b"444423123145565" {
            for down in [true, false] {
                for player in 0..2 {
                    let command = Shortcut::sample(
                        -1,
                        false,
                        false,
                        || keys.poll(|vk| vk == 0x79 || down && vk == 0x70 + key - b'1'),
                        || panic!(),
                    )
                    .unwrap();
                    shortcut(
                        r,
                        player,
                        command,
                        |digits| {
                            if !codes::recognized(digits) {
                                return false;
                            }
                            accepted.push((player, digits));
                            true
                        },
                        |event, actor| cues.push((event, actor)),
                    );
                }
            }
        }
        assert_eq!(accepted, [(0, 0x003fd863); 2]);
        assert_eq!(cues, [(9, PILOT), (21, PILOT)].repeat(2));
        assert_eq!((r.u32(INPUT), r.u32(INPUT + 4)), (0, 0));
    })
}

#[test]
fn replay_uses_only_recorded_confirmations_and_paired_sessions_ignore_both_sources() {
    for (role, paired) in [(0, false), (-1, true)] {
        for replay in [false, true] {
            assert_eq!(
                Shortcut::sample(role, paired, replay, || panic!(), || panic!()),
                None
            );
        }
    }
    assert_eq!(
        Shortcut::sample(-1, false, true, || panic!(), || None),
        None
    );
    visit(|r| {
        r.set_player(1, OTHER);
        r.set_u32(INPUT, 11);
        let command = Shortcut::sample(-1, false, true, || panic!(), || Some(0x4e)).unwrap();
        let mut events = vec![];
        shortcut(
            r,
            1,
            command,
            |digits| {
                assert_eq!(digits, 0x4e);
                assert_eq!(r.u32(INPUT + 4), digits);
                true
            },
            |event, actor| {
                events.push((event, actor));
                r.set_player(1, BODY);
            },
        );
        assert_eq!(events, [(9, OTHER), (21, BODY)]);
        assert_eq!((r.u32(INPUT), r.u32(INPUT + 4)), (11, 0x4e));
    })
}

#[test]
fn exit_status_uses_current_session_after_outro() {
    visit(|r| {
        for (phase, status) in [
            (LEAVE, Status::Leave),
            (RETRY, Status::Retry),
            (RELOAD, Status::Retry),
            (BOARD, Status::Other),
        ] {
            r.set_u32(PHASE, phase);
            assert_eq!(result(r, || panic!()), status);
        }
        for phase in [RESULT, ALT_RESULT] {
            r.set_u32(PHASE, phase);
            r.set_u32(SESSION_A + RESULT_B, 0);
            assert_eq!(result(r, || panic!()), Status::Success);
            r.set_u32(SESSION_A + RESULT_B, 1);
            assert_eq!(result(r, || panic!()), Status::Defeat);
        }
        r.set_u32(PHASE, SUCCESS);
        r.set_u32(COUNTDOWN, u32::MAX);
        assert_eq!(result(r, || panic!()), Status::Success);
        r.set_u32(COUNTDOWN, 0);
        assert_eq!(result(r, || true), Status::Success);
        result(r, || {
            r.set_u32(PHASE, OUTRO);
            let source = Samples::new(&[0]);
            let (mut time, _) = frame::Timeline::begin(&source);
            r.set_u32(CLOCK, u32::MAX);
            time.publish(r, || {}, |_| {}, |_| {}, |_| {});
            r.set_u32(CLOCK, 2);
            time.outro_tick(r);
            assert_eq!(r.u32(DELTA), 3);
            time.outro_tick(r);
            assert_eq!(r.u32(DELTA), 0);
            r.set_u32(SESSION, OTHER);
            false
        })
        .publish(r);
        assert_eq!((r.u32(SESSION_A + STATUS), r.u32(OTHER + STATUS)), (0, 3));
    })
}
