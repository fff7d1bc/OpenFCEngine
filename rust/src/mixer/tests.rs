use super::*;

const LIVE: Levels = Levels {
    muted: false,
    speech: 100,
};
const PCM: Format = Format {
    channels: 1,
    width: 2,
    rate: 22050,
};

fn request(m: &mut Mixer, frames: usize, stamp: u64) {
    let mut first = 0;
    while first < frames {
        let n = (frames - first).min(BLOCK);
        m.mix(first, &mut vec![[0.0; 2]; n], LIVE, || stamp);
        first += n;
    }
}

#[test]
fn format_and_generation_checks_before_sample_access() {
    for (channels, bits, rate) in [(0, 8, 22050), (3, 8, 22050), (1, 12, 22050), (1, 16, 65536)] {
        assert!(Format::new(channels, bits, rate).is_none());
    }
    let mut m = Mixer::new();
    assert!(!m.play(0, false));
    assert_eq!(m.duplicate(0), 0);
    assert!(!m.rewind(0));
    assert!(!m.levels(0, 127, 64, |_| 1.0));
    assert_eq!(m.cursor(0, || (0, 1)), None);
    for original_first in [false, true] {
        for attempts in [0, 1, 3] {
            let ids: [u32; BUFFERS] = core::array::from_fn(|i| {
                let id = m.create(PCM, PCM.silence(128).unwrap());
                assert_eq!(m.index(id), Some(i));
                id
            });
            assert!(m.upload(ids[0], 126, &[0x56, 0x57, 0x58, 0x59]));
            assert!(!m.upload(ids[0], 128, &[1]));
            assert!(!m.upload(ids[0], 0, &[0; 129]));
            assert_eq!(m.create(PCM, vec![0; 64]), 0);
            let source = m.voices[0].sample.unwrap();
            for _ in 0..attempts {
                assert_eq!(m.duplicate(ids[0]), 0);
                assert_eq!(m.samples[source].owners, 1);
                assert_eq!(m.counts().buffers, 256);
                assert_eq!(m.samples[source].bytes[127], 0x57);
                assert_eq!(m.samples[source].bytes[0], 0x58);
            }
            let old = ids[BUFFERS - 1];
            m.release(old);
            let copy = m.duplicate(ids[0]);
            assert_ne!(copy, old);
            assert_eq!(m.samples[source].owners, 2);
            assert!(m.play(copy, true));
            m.stop(old);
            m.release(old);
            assert!(m.voices[BUFFERS - 1].playing);
            let (retired, survivor) = if original_first {
                (ids[0], copy)
            } else {
                (copy, ids[0])
            };
            m.release(retired);
            assert_eq!(m.samples[source].owners, 1);
            assert!(m.upload(survivor, 1, &[3, 4]));
            assert_eq!(m.samples[source].bytes[2], 4);
            m.release(survivor);
            for &id in &ids[1..BUFFERS - 1] {
                m.release(id);
            }
            assert_eq!(m.counts().buffers, 0);
        }
    }
}

#[test]
fn device_cursor_starts_at_the_request_boundary() {
    let mut m = Mixer::new();
    let n = 32768;
    let start = n - 600;
    for period in [1024, 2048, 8192, 8194, 16384] {
        let id = m.create(PCM, PCM.silence(n * 2).unwrap());
        assert!(m.play(id, true));
        m.voices[0].position = f64::from(start);
        request(&mut m, period, 0);
        assert_eq!(
            m.voices[0].position,
            (start as usize + period / 2) as f64 % f64::from(n)
        );
        for frame in (0..period).step_by(13) {
            assert_eq!(
                m.cursor(id, || (frame as u64, 44100)),
                Some((start + frame as u32 / 2) % n * 2)
            );
        }
        let end = period as u64 + 81;
        let first = m.cursor(id, || (end, 44100));
        assert_eq!(first, Some(m.voices[0].position as u32 * 2));
        request(&mut m, period, end);
        assert_eq!(m.cursor(id, || (end, 44100)), first);
        m.release(id);
    }
}

#[test]
fn seeks_between_blocks_never_count_the_first_block_twice() {
    let mut m = Mixer::new();
    let id = m.create(Format { rate: 44100, ..PCM }, vec![0; 2048]);
    assert!(m.play(id, true));
    request(&mut m, 16384, 0);
    assert_eq!(m.cursor(id, || (1030, 44100)), Some(12));
    request(&mut m, 8192, 20000);
    m.voices[0].position = 37.0;
    m.voices[0].mixed = false;
    m.mix(8192, &mut [[0.0; 2]; 32], LIVE, || {
        panic!("second clock read")
    });
    assert_eq!(m.cursor(id, || (28191, 44100)), Some(74));
    assert_eq!(m.cursor(id, || (28202, 44100)), Some(94));
    m.voices[0].format.rate = 88200;
    assert_eq!(m.cursor(id, || (28302, 44100)), Some(138));
    m.voices[0].format.rate = 44100;
    assert!(m.rewind(id) && m.play(id, false));
    request(&mut m, 256, 28302);
    assert!(m.voices[0].playing && !m.voices[0].looping);
    request(&mut m, 1024, 28302);
    assert!(!m.voices[0].playing);
    assert_eq!(m.cursor(id, || (28302, 44100)), Some(0));
}

#[test]
fn hidden_duplicate_is_silent_from_the_first_frame_but_advances_normally() {
    let mut m = Mixer::new();
    m.prepare(f64::sin, f64::cos);
    let power = |db| 10.0_f32.powf(db);
    assert!(!m.focused(0, Some(true), None, power));
    for (format, bytes) in [
        (PCM, [0, 64].repeat(256)),
        (Format::new(1, 8, 22050).unwrap(), vec![160; 256]),
    ] {
        let original = m.create(format, bytes);
        assert!(m.levels(original, 127, 0, power));
        let id = m.duplicate(original);
        assert!(m.focused(id, Some(true), None, power));
        let mut frames = [[0.0; 2]; 64];
        m.mix(0, &mut frames, LIVE, || 0);
        assert_eq!(frames, [[0.0; 2]; 64]);
        let i = m.index(id).unwrap();
        assert_eq!(m.voices[i].position, 32.0);
        assert!(m.focused(id, None, Some((127, 96)), power));
        m.mix(0, &mut frames, LIVE, || 0);
        assert!(frames[0][1] > frames[0][0] && frames[0][0] > 0.0);
        assert_eq!(m.voices[i].position, 64.0);
        assert!(m.focused(id, None, None, power));
        frames.fill([0.0; 2]);
        m.mix(0, &mut frames, LIVE, || 0);
        assert_eq!(frames, [[0.0; 2]; 64]);
        assert_eq!(m.voices[i].position, 96.0);
        assert!(m.levels(id, 0, 64, power));
        m.mix(0, &mut frames, LIVE, || 0);
        assert!(frames[0].iter().all(|&x| x > 0.0));
        m.release(id);
        m.release(original);
    }
}

#[test]
fn silent_speech_still_advances_and_emits_the_complete_end_event() {
    let mut m = Mixer::new();
    m.prepare(f64::sin, f64::cos);
    for percent in (0..=200).step_by(50) {
        for (volume, pan) in [(127, 64), (35, 90), (101, 28)] {
            let id = m.create(Format::new(1, 8, 22050).unwrap(), vec![160; 256]);
            assert!(m.levels(id, volume, pan, |db| 10.0_f32.powf(db)));
            m.speaker(id);
            assert!(m.voices[0].speech && m.play(id, false));
            let levels = Levels {
                speech: percent,
                ..LIVE
            };
            let mut sample = [[0.0; 2]; 512];
            m.mix(0, &mut sample[..117], levels, || 0);
            assert_eq!(m.voices[0].position, 58.5);
            m.mix(117, &mut sample[117..], levels, || 0);
            assert_eq!(m.voices[0].position, 256.0);
            let gains = m.voices[0].gains;
            for frame in sample.iter().step_by(2) {
                for i in 0..2 {
                    assert!((frame[i] - 0.25 * percent as f32 / 100.0 * gains[i]).abs() < 0.00001);
                }
            }
            if percent == 0 {
                assert!(sample.iter().all(|&x| x == [0.0; 2]));
            } else if pan < 64 {
                assert!(sample[0][0] > sample[0][1]);
            } else {
                assert!(sample[0][0] < sample[0][1]);
            }
            let mut out = [[0.0; 2]];
            m.mix(0, &mut out, levels, || 0);
            assert!(!m.voices[0].playing);
            assert_eq!(out, [[0.0; 2]]);
            m.release(id);
        }
    }
}

#[test]
fn speech_tagging_effects_mute_and_linked_peak_gain() {
    let mut m = Mixer::new();
    m.prepare(f64::sin, f64::cos);
    let voice = m.create(Format::new(1, 8, 22050).unwrap(), vec![160; 256]);
    assert!(m.play(voice, false));
    let quiet = Levels { speech: 0, ..LIVE };
    let mut out = [[0.0; 2]];
    m.mix(0, &mut out, quiet, || 0);
    assert_eq!(out, [[0.25; 2]]);
    m.voices[0].format.rate = 16000;
    m.speaker(voice);
    let mut muted = [[0.0; 2]];
    m.mix(0, &mut muted, quiet, || 0);
    assert_eq!(muted, [[0.0; 2]]);
    assert!(m.voices[0].position > 0.5);
    let effects = m.create(PCM, [0, 64].repeat(256));
    assert!(m.play(effects, false));
    let mut effect = [[0.0; 2]];
    m.mix(0, &mut effect, quiet, || 0);
    assert_eq!(effect, [[0.5; 2]]);
    m.mix(
        0,
        &mut muted,
        Levels {
            muted: true,
            ..quiet
        },
        || 0,
    );
    assert_eq!(muted, [[0.0; 2]]);
    assert_eq!(m.voices[1].position, 1.0);
    m.voices[1].gains = [2.0, 1.0];
    m.voices[0].format.rate = 22050;
    let mut sum = [[0.0; 2]; 160];
    m.mix(
        0,
        &mut sum,
        Levels {
            speech: 200,
            ..LIVE
        },
        || 0,
    );
    let mut output = [[0; 2]; 160];
    Limiter::new().pack(&sum, &mut output, true, false);
    assert!(output[..64].iter().all(|&x| x == [0; 2]));
    for &[l, r] in &output[64..] {
        assert!((31940..32200).contains(&l));
        assert!((i32::from(l) * 2 - i32::from(r) * 3).abs() <= 3);
    }
}

#[test]
fn clicks_replace_only_the_named_slot_and_shutdown_drops_all_owners() {
    let mut m = Mixer::new();
    m.prepare(f64::sin, f64::cos);
    let id = m.create(PCM, vec![0; 512]);
    m.voices[0].position = 37.0;
    let filter = m.menu_filter();
    let click = || Click::convert(&[160; 256], &filter).unwrap();
    let original = click();
    assert_eq!(original.samples.len(), 1024);
    assert_eq!(m.queue(click()), 0);
    for step in 0..8 {
        m.close_click(1);
        assert_eq!(m.queue(click()), 1);
        assert_eq!(m.counts().streams, 2);
        let mut out = [[0.0; 2]; 117];
        m.mix(0, &mut out, LIVE, || 0);
        assert_eq!(m.voices[0].position, 37.0);
        // The first click advances between blocks. Its fractional phases
        // are truncated to signed PCM before summing the new click.
        let expected = (f32::from(original.samples[step * 117]) + 8192.0) / 32768.0;
        assert_eq!(out[0], [expected; 2]);
    }
    assert!(m.duplicate(id) != 0);
    m.shutdown();
    assert_eq!((m.counts().buffers, m.counts().streams), (0, 0));
    assert_eq!(m.index(id), None);
    assert_ne!(m.create(PCM, vec![0; 512]), id);
}
