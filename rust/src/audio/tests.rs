use super::*;
use crate::{
    actors::{PLAYER_COUNT, fields, pilots},
    mission::{level::ROLE, phase::SPLIT},
    records::fixture,
};
use core::cell::{Cell, RefCell};

pub(super) const HEADER: u32 = 0x491000;
pub(super) const WAVE: u32 = 0x492000;
const PILOT: u32 = 0x493000;
const BLOCK: u32 = 0x494000;
const DATA: u32 = 0x495000;
const TRACK: u32 = 0x496000;
const SECOND: u32 = 0x497000;

#[derive(Default)]
pub(super) struct Sink {
    next: Cell<u32>,
    uploads: RefCell<Vec<(u32, u32, u32, u8)>>,
    plays: RefCell<Vec<(u32, bool)>>,
    levels: RefCell<Vec<(u32, i8, i8)>>,
    silenced: RefCell<Vec<u32>>,
    stops: RefCell<Vec<u32>>,
    released: RefCell<Vec<u32>>,
    pub fail_upload: Cell<bool>,
    pub fail_play: Cell<bool>,
    cursor: Cell<Option<u32>>,
}

impl Mixer for Sink {
    fn open(&self) -> bool {
        true
    }
    fn create(&self, _: u32, channels: u32, bits: u32, rate: u32) -> u32 {
        assert!(matches!(
            (channels, bits, rate),
            (1, 8 | 16, 22050) | (2, 8, 14260)
        ));
        self.next.set(self.next.get() + 1);
        self.next.get()
    }
    fn duplicate(&self, buffer: u32) -> u32 {
        assert!(buffer != 0);
        self.create(1, 1, 16, 22050)
    }
    fn release(&self, buffer: u32) {
        self.released.borrow_mut().push(buffer);
    }
    fn upload(&self, r: Records<'_>, buffer: u32, offset: u32, source: u32, bytes: u32) -> bool {
        self.uploads
            .borrow_mut()
            .push((buffer, offset, bytes, r.u8(source)));
        !self.fail_upload.get()
    }
    fn rewind(&self, _: u32) {}
    fn play(&self, buffer: u32, looped: bool) -> bool {
        self.plays.borrow_mut().push((buffer, looped));
        !self.fail_play.get()
    }
    fn stop(&self, buffer: u32) {
        self.stops.borrow_mut().push(buffer);
    }
    fn levels(&self, buffer: u32, gain: i8, pan: i8) {
        self.levels.borrow_mut().push((buffer, gain, pan));
    }
    fn focused(&self, buffer: u32, start: Option<bool>, levels: Option<(i8, i8)>) -> bool {
        if let Some(looped) = start
            && !self.play(buffer, looped)
        {
            return false;
        }
        let (gain, pan) = levels.unwrap_or_else(|| {
            self.silenced.borrow_mut().push(buffer);
            (0, CENTER as i8)
        });
        self.levels(buffer, gain, pan);
        true
    }
    fn cursor(&self, _: u32) -> Option<u32> {
        self.cursor.get()
    }
    fn effects(&self, _: i32) {}
    fn speaker(&self, _: u32) {}
}

pub(super) fn visit(f: impl FnOnce(Records<'_>, &Bus<'_, Sink>)) {
    fixture(0x480000, 0xb0000, |r| {
        let stream = stream::Session::new();
        let mixer = Sink::default();
        let scene = State::new(Audio::new());
        let bus = Bus {
            scene: &scene,
            mix: Mix {
                r,
                mixer: &mixer,
                stream: &stream,
            },
        };
        r.set_player(0, PILOT);
        r.set_u32(PILOT + 172, BLOCK);
        r.set_u32(PILOT + fields::ID, 177);
        r.set_u16(0x48b8c8 + 2048, 32768);
        bus.with(|a, cx| a.begin(cx.mixer));
        f(r, &bus);
        bus.with(|a, cx| a.end(cx));
    });
}
fn pair(r: Records<'_>, bus: &Bus<'_, Sink>) {
    r.set_u32(PLAYER_COUNT, 2);
    r.set_u8(SPLIT, 1);
    r.set_player(1, SECOND);
    let block = SECOND + 0x1000;
    r.set_u32(SECOND + pilots::BLOCK, block);
    r.set_u8(block + pilots::INDEX, 1);
    r.set_u32(SECOND + 80, 0x40000);
    bus.enable(true);
    bus.with(|a, _| {
        a.listener(0, [0, 0, 0], 0);
        a.listener(1, [0x40000, 0, 0], 2048);
    });
    bus.tick(2);
}
fn write(r: Records<'_>, at: u32, bytes: &[u8]) {
    for (i, &byte) in bytes.iter().enumerate() {
        r.set_u8(at + i as u32, byte);
    }
}
pub(super) fn wave(r: Records<'_>, number: u8, looped: bool) -> u32 {
    let size = if looped { 112 } else { 52 };
    write(
        r,
        HEADER,
        &[
            number,
            0,
            33,
            0,
            15,
            2,
            u8::from(looped),
            1,
            17,
            69,
            70,
            129,
        ],
    );
    write(r, WAVE, b"RIFF");
    r.set_u32(WAVE + 4, size - 8);
    write(r, WAVE + 8, b"WAVEfmt ");
    r.set_u32(WAVE + 16, 16);
    r.set_u16(WAVE + 34, 16);
    write(r, WAVE + 36, b"data");
    r.set_u32(WAVE + 40, 8);
    write(r, WAVE + 44, &[1, 2, 3, 4, 5, 6, 7, 8]);
    if looped {
        write(r, WAVE + 52, b"smpl");
        r.set_u32(WAVE + 56, 52);
        r.set_u32(WAVE + 104, 1);
        r.set_u32(WAVE + 108, 2);
    }
    size
}

#[test]
fn catalogue_aliases_prefix_and_failed_match() {
    visit(|r, bus| {
        bus.with(|a, cx| {
            let size = wave(r, 9, true);
            let book = DATA;
            let item = book + 64;
            let base = HEADER - 10;
            r.set_u32(book, base);
            r.set_u32(book + 24, u32::from_be_bytes(*b"Cshd"));
            r.set_u32(book + 32, 22);
            r.set_u16(base, 4);
            r.set_u16(base + 2, 1);
            r.set_u16(base + 6, 1);
            r.set_u16(base + 8, 10);
            assert!(!a.release_resource(cx, book));
            r.set_u32(item, WAVE);
            r.set_u32(item + 24, u32::from_be_bytes(*b"Cwav"));
            r.set_u32(item + 28, 33);
            r.set_u32(item + 32, size);
            assert!(a.release_resource(cx, item));
            assert_eq!((r.u8(HEADER), r.u8(HEADER + 4)), (0, 10));
            let bank = &mut a.pool.bank;
            assert_eq!(bank.lookup(17, true), Some(Sample(0)));
            assert_eq!(bank[Sample(0)].prefix, Some(Sample(1)));
            assert_eq!(&*cx.mixer.uploads.borrow(), &[(2, 0, 4, 3), (3, 0, 2, 1)]);
            for id in 0..=255 {
                assert_eq!(
                    bank.lookup(id, true).is_some(),
                    matches!(id, 17 | 69 | 70 | 129)
                );
                assert_eq!(bank.lookup(id, false).is_some(), matches!(id, 70 | 129));
            }
            assert_eq!(bank.lookup(u32::MAX, true), None);
            assert!(bank.find(r, cx.mixer, book, 33, WAVE, size - 1));
            r.set_u32(WAVE + 56, 255);
            assert!(bank.load(r, cx.mixer, HEADER, WAVE, size).is_none());
            assert_eq!(cx.mixer.next.get(), 3);
            assert_eq!(a.reset_samples(cx.mixer), [book, 0]);
            assert_eq!(&*cx.mixer.released.borrow(), &[2, 3]);
        })
    });
}

#[test]
fn generated_prefix_collision_releases_only_the_overwritten_buffer() {
    visit(|r, bus| {
        bus.with(|a, cx| {
            let size = wave(r, 100, true);
            let s = a.pool.bank.load(r, cx.mixer, HEADER, WAVE, size).unwrap();
            assert_eq!(s, Sample(0));
            let group = &a.pool.bank[s];
            assert_eq!((group.prefix, group.count), (Some(s), 2));
            // Registration and cursor order match the C catalogue. The prefix
            // replaces slot zero and the second, empty slot still fails first.
            assert_eq!(group.variants.map(|v| v.buffer), [3, 0, 0, 0]);
            assert_eq!(&*cx.mixer.uploads.borrow(), &[(2, 0, 4, 3), (3, 0, 2, 1)]);
            assert_eq!(&*cx.mixer.released.borrow(), &[2]);
            a.event(cx, 70, 0);
            assert!(cx.mixer.plays.borrow().is_empty());
            a.event(cx, 70, 0);
            assert_eq!(&*cx.mixer.plays.borrow(), &[(3, true)]);
            a.clear(cx);
            a.reset_samples(cx.mixer);
            assert_eq!(&*cx.mixer.released.borrow(), &[2, 3, 0]);
        })
    });
}

#[test]
fn sample_ownership_and_stale_handle_after_displacement() {
    visit(|r, bus| {
        bus.with(|a, cx| {
            let size = wave(r, 9, true);
            let m = cx.mixer;
            let pool = &mut a.pool;
            let s = pool.bank.load(r, m, HEADER, WAVE, size).unwrap();
            let first = pool.take(m, 50, Kind::Spatial, Some(s)).unwrap();
            let second = pool.take(m, 50, Kind::Spatial, Some(s)).unwrap();
            assert!(pool.take(m, 127, Kind::Transient, Some(s)).is_none());
            assert!(pool.play(m, s, first, Output::Shared { gain: 101, pan: 32 }));
            assert!(pool.play(m, s, second, Output::Shared { gain: 80, pan: 76 }));
            assert_eq!((pool.buffer(first), pool.buffer(second)), (2, 4));
            pool.duck(m, true);
            pool.duck(m, false);
            assert_eq!(
                &*m.levels.borrow(),
                &[
                    (2, 101, 32),
                    (4, 80, 76),
                    (4, 40, 76),
                    (2, 50, 32),
                    (4, 80, 76),
                    (2, 101, 32)
                ]
            );
            let held = Some(pool.hold(first));
            pool.own(first);
            assert_eq!(pool.take(m, 50, Kind::Transient, Some(s)), None);
            assert_eq!(pool.take(m, 51, Kind::Transient, Some(s)), Some(first));
            assert!(pool.resolve(held).is_none());
            assert!(!pool.bank[s].variants[0].borrowed);
            pool.stop(m, second);
            assert_eq!(&*m.released.borrow(), &[4]);
        })
    });
}

#[test]
fn player_channels_share_samples_but_not_ownership() {
    visit(|r, bus| {
        bus.enable(true);
        bus.with(|a, cx| {
            let size = wave(r, 1, false);
            r.set_u8(HEADER + 8, 34);
            r.set_u8(HEADER + 5, 4);
            a.pool.bank.load(r, cx.mixer, HEADER, WAVE, size).unwrap();
            a.listener(0, [0, 0, 0], 0);
            a.listener(2, [1, 2, 3], 8193);
            a.set_effects(cx.mixer, 240);
            assert_eq!(a.effects(), 127);
            a.repeat(cx, PILOT, 34);
            a.repeat(cx, PILOT, 34);
            a.sound_loop(cx, 32, PILOT);
            a.sound_loop(cx, 32, PILOT);
            assert_eq!(&*cx.mixer.plays.borrow(), &[(2, false), (3, false)]);
            a.follow(cx, 255, PILOT);
            a.point(cx, 70, [17, 0]);
            assert_eq!(cx.mixer.plays.borrow().len(), 3);
        });
        r.set_u32(REAL_CLOCK, 300);
        bus.tick(1);
        r.set_u32(REAL_CLOCK, 329);
        bus.tick(1);
        assert_eq!(&*bus.mix.mixer.stops.borrow(), &[3]);
        r.set_u32(REAL_CLOCK, 330);
        bus.tick(1);
        assert_eq!(&*bus.mix.mixer.stops.borrow(), &[3, 2]);
        bus.enable(false);
    });
}

#[test]
fn focused_world_uses_one_pose_and_leaves_split_and_solo_mix_intact() {
    visit(|r, bus| {
        pair(r, bus);
        bus.with(|a, cx| {
            let size = wave(r, 1, false);
            r.set_u8(HEADER + 5, 4);
            a.pool.bank.load(r, cx.mixer, HEADER, WAVE, size).unwrap();
            r.set_local(Some(0), Some(1));
            a.point(cx, 70, [0x8000, 0]);
            a.point(cx, 70, [0x48000, 0]);
            r.set_local(Some(1), Some(0));
            a.point(cx, 70, [0x8000, 0]);
            a.point(cx, 70, [0x48000, 0]);
            assert_eq!(
                cx.mixer.levels.take(),
                [(2, 96, 96), (3, 0, 64), (4, 0, 64), (5, 96, 32)]
            );
            assert_eq!(cx.mixer.silenced.take(), [3, 4]);
            a.clear(cx);
            r.set_local(None, None);
            a.point(cx, 70, [0x8000, 0]);
            a.event(cx, 70, PILOT);
            a.event(cx, 70, SECOND);
            assert_eq!(
                cx.mixer.levels.take(),
                [(2, 96, 112), (6, 127, 0), (7, 127, 127)]
            );
            a.clear(cx);
        });
        r.clear_player(1);
        r.set_u32(PLAYER_COUNT, 1);
        r.set_u8(SPLIT, 0);
        bus.tick(1);
        bus.with(|a, cx| {
            a.point(cx, 70, [0x8000, 0]);
            a.event(cx, 70, PILOT);
            assert_eq!(cx.mixer.levels.take(), [(2, 96, 96), (8, 127, 64)]);
        });
    });
}

#[test]
fn private_cues_keep_their_voice_and_admission_score_while_muted() {
    visit(|r, bus| {
        pair(r, bus);
        bus.with(|a, cx| {
            let size = wave(r, 1, false);
            r.set_u8(HEADER + 5, 4);
            r.set_u8(HEADER + 7, 0);
            write(r, HEADER + 8, &[7, 8, 13, 14]);
            a.pool.bank.load(r, cx.mixer, HEADER, WAVE, size).unwrap();
            for (view, own, other) in [(0, PILOT, SECOND), (1, SECOND, PILOT)] {
                r.set_local(Some(view), None);
                for event in [7, 8, 13, 14] {
                    a.event(cx, event, other);
                }
                // A fifth, audible cue cannot displace an equal-priority silent one.
                a.event(cx, 7, own);
                let levels = cx.mixer.levels.take();
                assert_eq!(levels.len(), 4);
                assert_eq!(cx.mixer.silenced.take().len(), 4);
                assert!(levels.iter().all(|&(_, gain, pan)| (gain, pan) == (0, 64)));
                a.clear(cx);
                a.event(cx, 7, own);
                a.event(cx, 8, 0);
                assert_eq!(
                    cx.mixer
                        .levels
                        .take()
                        .iter()
                        .map(|&(_, g, p)| (g, p))
                        .collect::<Vec<_>>(),
                    [(127, 64); 2]
                );
                a.clear(cx);
            }
            r.set_local(None, None);
            r.set_u8(SPLIT, 0);
            r.set_u32(ROLE, 1);
            a.event(cx, 7, PILOT);
            assert!(cx.mixer.levels.borrow().is_empty());
        });
    });
}

#[test]
fn map_cue_is_private_even_when_both_pilots_are_adjacent() {
    visit(|r, bus| {
        pair(r, bus);
        r.set_local(Some(1), None);
        bus.with(|a, cx| {
            let size = wave(r, 1, false);
            r.set_u8(HEADER + 5, 4);
            r.set_u8(HEADER + 7, 0);
            write(r, HEADER + 8, &[61, 62]);
            a.pool.bank.load(r, cx.mixer, HEADER, WAVE, size).unwrap();
            a.listener(1, [0x8000, 0, 0], 2048);
            a.event(cx, 61, PILOT);
            a.event(cx, 62, PILOT);
            a.event(cx, 62, SECOND);
            assert_eq!(
                cx.mixer.levels.take(),
                [(2, 96, 96), (3, 0, 64), (4, 127, 64)]
            );
            assert_eq!(cx.mixer.silenced.take(), [3]);
            a.pool.duck(cx.mixer, true);
            a.pool.duck(cx.mixer, false);
            assert_eq!(cx.mixer.silenced.take(), [3]);
        });
    });
}

#[test]
fn focused_loops_and_repeats_follow_the_other_pilot_without_restarting() {
    visit(|r, bus| {
        pair(r, bus);
        r.set_local(Some(1), Some(0));
        let mixer = bus.mix.mixer;
        bus.with(|a, cx| {
            let size = wave(r, 1, true);
            r.set_u8(HEADER + 8, 34);
            a.pool.bank.load(r, mixer, HEADER, WAVE, size).unwrap();
            a.repeat(cx, PILOT, 34);
            a.sound_loop(cx, 32, PILOT);
            a.listener(1, [0x8000, 0, 0], 2048);
        });
        // The peer is at the world origin, also the direct-sound sentinel.
        assert_eq!(
            mixer.plays.take(),
            [(2, true), (3, false), (4, true), (5, false)]
        );
        assert_eq!(
            mixer.levels.take(),
            [(2, 0, 64), (3, 0, 64), (4, 0, 64), (5, 0, 64)]
        );
        assert_eq!(mixer.silenced.take(), [2, 3, 4, 5]);
        r.set_u32(REAL_CLOCK, 300);
        bus.tick(2);
        assert_eq!(mixer.levels.take(), [(2, 96, 96), (4, 96, 96)]);
        bus.with(|a, _| a.listener(1, [0x20000, 0, 0], 0));
        r.set_u32(REAL_CLOCK, 329);
        bus.tick(2);
        assert_eq!(mixer.levels.take(), [(2, 0, 64), (4, 0, 64)]);
        assert!(mixer.stops.borrow().is_empty());
        bus.with(|a, _| a.listener(1, [0x8000, 0, 0], 0));
        r.set_u32(REAL_CLOCK, 330);
        bus.tick(2);
        assert_eq!(mixer.stops.take(), [2]);
        assert_eq!(mixer.levels.take(), [(4, 96, 32)]);
        assert!(mixer.plays.borrow().is_empty());
    });
}

#[test]
fn focused_bound_speech_follows_range_without_changing_expiry() {
    visit(|r, bus| {
        pair(r, bus);
        r.set_local(Some(1), None);
        bus.bind(7, PILOT);
        bus.play(7, 22050, DATA);
        assert_eq!(bus.mix.mixer.levels.take(), [(2, 0, 64)]);
        assert_eq!(bus.mix.mixer.silenced.take(), [2]);
        bus.with(|a, _| a.listener(1, [0x8000, 0, 0], 2048));
        r.set_u32(REAL_CLOCK, 300);
        bus.tick(2);
        assert_eq!(bus.mix.mixer.levels.take(), [(2, 127, 96)]);
        assert!(bus.with(|a, _| a.speech_active()));
        r.set_u32(REAL_CLOCK, 301);
        bus.tick(2);
        assert!(!bus.with(|a, _| a.speech_active()));
    });
}

#[test]
fn focused_mix_keeps_hidden_prop_priority_and_voice_competition() {
    visit(|r, bus| {
        pair(r, bus);
        bus.with(|a, cx| {
            let size = wave(r, 1, false);
            r.set_u8(HEADER + 5, 1);
            a.pool.bank.load(r, cx.mixer, HEADER, WAVE, size).unwrap();
            let remote = a.add_source(69, 300, [0x40000, 0]);
            let nearby = a.add_source(69, 301, [0x8000, 0]);
            for (view, gain) in [(0, 0), (1, 127), (0, 0)] {
                r.set_local(Some(view), None);
                a.tick_sources(cx);
                assert!(a.audible(remote) && a.audible(nearby));
                assert_eq!(cx.mixer.levels.take(), [(2, gain, 64)]);
            }
            assert_eq!(cx.mixer.plays.take(), [(2, false)]);
            assert!(cx.mixer.stops.borrow().is_empty());
        });
    });
}

fn prepare_radio(r: Records<'_>, bus: &Bus<'_, Sink>) {
    bus.mix.stream.with(|s| {
        s.resources = TRACK;
        s.buffers.speech = HEADER;
    });
    r.set_u32(HEADER, DATA);
    r.set_u32(DATA, 22050);
}

fn finish_line(r: Records<'_>, bus: &Bus<'_, Sink>) {
    let session = bus.mix.stream;
    session.service(r, bus);
    assert_eq!(session.with(|s| s.key()), 7);
    session.with(|s| s.media(stream::VOICE));
    session.finish_media(r, bus, HEADER, stream::VOICE);
}

#[test]
fn rejected_voice_does_not_repeat_or_block_the_next_request() {
    for fail_upload in [false, true] {
        visit(|r, bus| {
            let session = bus.mix.stream;
            let sink = bus.mix.mixer;
            prepare_radio(r, bus);
            assert!(session.request(r, bus, 7, PILOT, false));
            finish_line(r, bus);
            sink.fail_upload.set(fail_upload);
            sink.fail_play.set(!fail_upload);
            for _ in 0..3 {
                assert_eq!(session.radio_frame(r, bus), 0);
            }
            assert_eq!(sink.uploads.borrow().len(), 1);
            assert_eq!(sink.plays.borrow().len(), usize::from(!fail_upload));
            assert_eq!(sink.released.borrow().len(), 1);
            assert!(!bus.with(|a, _| a.speech_active() || a.pool.duck));
            assert!(session.request(r, bus, 8, PILOT, false));
        });
    }
}

#[test]
fn rejected_radio_restores_the_levels_of_other_sounds() {
    visit(|r, bus| {
        let session = bus.mix.stream;
        let sink = bus.mix.mixer;
        let effect = sink.create(32, 1, 8, 22050);
        bus.with(|a, _| {
            let slot = a.pool.take(sink, 100, Kind::Spatial, None).unwrap();
            a.pool.attach(slot, effect);
            a.pool
                .levels(sink, slot, Output::Shared { gain: 101, pan: 32 });
        });

        prepare_radio(r, bus);
        session.append(r, bus, 7);
        finish_line(r, bus);
        sink.fail_play.set(true);
        session.radio_frame(r, bus);
        let levels: Vec<_> = sink
            .levels
            .take()
            .into_iter()
            .filter(|&(buffer, _, _)| buffer == effect)
            .collect();
        assert_eq!(
            levels,
            [(effect, 101, 32), (effect, 50, 32), (effect, 101, 32)]
        );
        assert!(!bus.with(|a, _| a.speech_active() || a.pool.duck));
        assert!(session.request(r, bus, 8, PILOT, false));
    });
}

#[test]
fn queued_speech_cannot_follow_a_reused_slot_before_binding() {
    visit(|r, bus| {
        let session = bus.mix.stream;
        prepare_radio(r, bus);
        assert!(session.request(r, bus, 7, PILOT, false));
        r.set_u32(PILOT + fields::ID, 177 + 0x10000);
        finish_line(r, bus);
        let sink = bus.mix.mixer;
        for _ in 0..3 {
            assert_eq!(session.radio_frame(r, bus), 0);
        }
        assert!(
            sink.plays.borrow().is_empty(),
            "a replacement started the earlier owner's line"
        );
        assert!(!bus.with(|a, _| a.speech_active() || a.pool.duck));
        assert_eq!(
            sink.uploads.borrow().len(),
            1,
            "an abandoned line retried every frame"
        );
        assert_eq!(sink.stops.borrow().len(), 1);
        assert_eq!(sink.released.borrow().len(), 1);

        // A fresh request for the same resident clip can play for the new occupant.
        assert!(session.request(r, bus, 7, PILOT, false));
        session.service(r, bus);
        session.radio_frame(r, bus);
        assert_eq!(sink.plays.borrow().len(), 1);
        assert!(bus.with(|a, _| a.speech_active() && !a.pool.duck));
    });
}

#[test]
fn rebinding_the_same_clip_does_not_redirect_a_loaded_line() {
    visit(|r, bus| {
        bus.bind(7, PILOT);
        bus.with(|a, cx| assert!(a.load_speech(cx, 7, 22050, DATA)));
        r.set_u32(PILOT + fields::ID, 177 + 0x10000);
        bus.bind(7, PILOT);
        bus.with(|a, cx| {
            assert!(!a.start_speech(cx));
            assert!(a.speech.slot(&a.pool).is_none());
            assert!(cx.mixer.plays.borrow().is_empty());
        });
    });
}

#[test]
fn a_new_occupant_cannot_start_the_old_speakers_line() {
    visit(|r, bus| {
        bus.bind(7, PILOT);
        bus.with(|a, cx| {
            assert!(a.load_speech(cx, 7, 22050, DATA));
            let slot = a.speech.slot(&a.pool).unwrap();
            let voice = a.pool.buffer(slot);
            // The replacement shares the low 16 bits of the original ID.
            r.set_u32(PILOT + fields::ID, 177 + 0x10000);
            assert!(!a.start_speech(cx));
            assert!(!a.speech_active() && !a.pool.duck);
            assert!(a.speech.slot(&a.pool).is_none());
            assert!(cx.mixer.plays.borrow().is_empty());
            assert!(cx.mixer.levels.borrow().is_empty());
            assert_eq!(cx.mixer.stops.take(), [voice]);
            assert_eq!(cx.mixer.released.take(), [voice]);
        });
        // A fresh binding to that slot is valid, including for the same line.
        bus.bind(7, PILOT);
        bus.play(7, 22050, DATA);
        assert!(bus.with(|a, _| a.speech_active()));
        assert_eq!(bus.mix.mixer.plays.borrow().len(), 1);
    });
}

#[test]
fn a_recycled_voice_is_neither_started_nor_released_by_the_old_line() {
    visit(|_, bus| {
        bus.bind(7, PILOT);
        bus.with(|a, cx| {
            assert!(a.load_speech(cx, 7, 22050, DATA));
            let slot = a.speech.slot(&a.pool).unwrap();
            a.pool.stop(cx.mixer, slot);
            let replacement = a.pool.reserve(cx.mixer).unwrap();
            assert_eq!(replacement, slot);
            let handle = a.pool.hold(replacement);
            assert!(!a.start_speech(cx));
            a.stop_speech(cx);
            assert!(cx.mixer.plays.borrow().is_empty());
            assert_eq!(a.pool.resolve(Some(handle)), Some(replacement));
        });
    });
}

#[test]
fn a_changed_radio_key_cancels_the_waiting_spatial_line() {
    visit(|_, bus| {
        bus.bind(7, PILOT);
        bus.with(|a, cx| assert!(a.load_speech(cx, 7, 22050, DATA)));
        bus.bind(8, PILOT);
        bus.with(|a, cx| {
            assert!(!a.start_speech(cx));
            assert!(a.speech.slot(&a.pool).is_none());
            assert!(cx.mixer.plays.borrow().is_empty());
        });
    });
}

#[test]
fn speech_checks_generation_and_signed_inclusive_expiry() {
    visit(|r, bus| {
        bus.bind(7, PILOT);
        r.set_u32(REAL_CLOCK, 123);
        bus.play(7, 22050, DATA);
        assert!(bus.with(|a, _| a.speech_active()));
        r.set_u32(PILOT + fields::ID, 178);
        bus.tick(1);
        assert!(!bus.with(|a, _| a.speech_active()));
        bus.play(8, 22050, DATA);
        assert!(bus.with(|a, _| a.pool.duck));
        r.set_u32(REAL_CLOCK, 423);
        bus.tick(1);
        assert!(bus.with(|a, _| a.speech_active()));
        r.set_u32(REAL_CLOCK, 424);
        bus.tick(1);
        assert!(!bus.with(|a, _| a.speech_active() || a.pool.duck));
        bus.mix.mixer.fail_upload.set(true);
        bus.play(8, 22050, DATA);
        assert!(!bus.with(|a, _| a.speech_active()));
    });
}

#[test]
fn music_prefill_upload_failure_and_cursor_retry() {
    visit(|r, bus| {
        let s = bus.mix.stream;
        s.with(|s| s.reset_progress());
        let mixer = bus.mix.mixer;
        r.set_u32(TRACK, u32::from_be_bytes(*b"CTRL"));
        r.set_u32(TRACK + 12, 10);
        s.packet(r, bus, DATA, TRACK);
        s.with(|s| s.reader.stopped = true);
        bus.enable(true);
        mixer.fail_upload.set(true);
        mixer.fail_play.set(true);
        for i in 0..3 {
            let at = TRACK + 64 * i;
            r.set_u32(at, u32::from_be_bytes(*b"MSIC"));
            r.set_u32(at + 4, 64);
            r.set_u16(at + 20, 4);
            r.set_u16(at + 22, i as u16);
            s.packet(r, bus, DATA, at);
        }
        assert_eq!(bus.queued(), 2 * 515);
        bus.tick(1);
        assert_eq!(bus.queued(), 3 * 515);
        assert_eq!(
            &*mixer.uploads.borrow(),
            &[(1, 0, 36, 0), (1, 24512, 36, 0), (1, 49024, 36, 0)]
        );
        mixer.cursor.set(Some(24512));
        bus.tick(1);
        assert_eq!(bus.queued(), 2 * 515);
        mixer.cursor.set(Some(24511));
        bus.tick(1);
        assert_eq!(bus.queued(), 0);
    });
}
