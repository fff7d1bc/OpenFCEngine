use super::*;
use crate::records::fixture;
use core::cell::{Cell, RefCell};

pub(super) const HEADER: u32 = 0x491000;
pub(super) const WAVE: u32 = 0x492000;
const PILOT: u32 = 0x493000;
const BLOCK: u32 = 0x494000;
const DATA: u32 = 0x495000;
const TRACK: u32 = 0x496000;

#[derive(Default)]
pub(super) struct Sink {
    next: Cell<u32>,
    uploads: RefCell<Vec<(u32, u32, u32, u8)>>,
    plays: RefCell<Vec<(u32, bool)>>,
    levels: RefCell<Vec<(u32, i8, i8)>>,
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
        r.set_u32(PILOT + 8, 177);
        r.set_u16(0x48b8c8 + 2048, 32768);
        bus.with(|a, cx| a.begin(cx.mixer));
        f(r, &bus);
        bus.with(|a, cx| a.end(cx));
    });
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
            assert!(pool.play(m, s, first, 32, 101));
            assert!(pool.play(m, s, second, 76, 80));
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
fn speech_checks_generation_and_signed_inclusive_expiry() {
    visit(|r, bus| {
        bus.bind(7, PILOT);
        r.set_u32(REAL_CLOCK, 123);
        bus.play(7, 22050, DATA);
        assert!(bus.with(|a, _| a.speech_active()));
        r.set_u32(PILOT + 8, 178);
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
