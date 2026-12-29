use super::*;
use crate::records::fixture;
const ACTOR: u32 = 0x480200;
const BODY: Playback = Playback(ACTOR + 160);
const MODEL: u32 = 0x481000;
const TABLE: u32 = MODEL + 4;
fn run(test: impl FnOnce(Records<'_>)) {
    fixture(0x480000, 0x4000, test);
}

fn descriptor(r: Records<'_>, index: u32, range: (i16, i16), next: u8, event: u16) {
    let clip = TABLE + index * CLIP_BYTES;
    r.set_u8(clip, next);
    r.set_u8(clip + KIND, 1);
    r.set_u16(clip + FIRST, range.0 as u16);
    r.set_u16(clip + LAST, range.1 as u16);
    r.set_u16(clip + EVENT, event);
    r.set_u32(clip + PERIOD, 70);
}

#[test]
fn reverse_starts_on_first_and_follows_keep_only_remaining_time() {
    run(|r| {
        descriptor(r, 0, (9, 9), 1, (5 << 10) | 9);
        descriptor(r, 1, (15, 13), 1, (4 << 10) | 15);
        BODY.initialize(r, MODEL, Start::Forward, 0);
        assert_eq!(BODY.step(r, None, 70, 0), 0);
        assert_eq!(r.u16(BODY.0 + FRAME), 9);
        assert_eq!(BODY.step(r, None, 71, 0), 1 | (4 << 1));
        assert_eq!(r.u16(BODY.0 + FRAME), 14);
        assert_eq!(r.u32(BODY.0 + BUDGET), 1);
        BODY.start(r, 1, Start::Reverse, 0);
        assert_eq!(r.u16(BODY.0 + FRAME), 15);
        assert_eq!(r.u16(BODY.0 + END), 15);
        assert_eq!(r.u8(BODY.0 + DIRECTION), 1);
        assert_eq!(r.u32(BODY.0 + BUDGET), 0);
    });
}

#[test]
fn select_hold_and_resume_share_the_inbox_with_actor_commands() {
    run(|r| {
        descriptor(r, 0, (0, 3), 0, 0);
        descriptor(r, 1, (3, 6), 1, 0);
        let actor = Actor::at(ACTOR).unwrap();
        BODY.initialize(r, MODEL, Start::Forward, 0);
        for (i, pair) in [0x7201, 0x0132, 0xff34, 0x5142].into_iter().enumerate() {
            r.set_u16(messages::slot(actor, i as u32), pair);
        }
        assert_eq!(BODY.step(r, Some(actor), 80, 0), 0);
        assert_eq!(r.u8(BODY.0 + INDEX), 1);
        assert_eq!(r.u16(BODY.0 + FRAME), 255);
        assert_eq!(r.u32(BODY.0 + BUDGET), 0);
        assert_eq!(r.u16(messages::slot(actor, 0)), 0x7201);
        assert_eq!(r.u16(messages::slot(actor, 1)), 0x5142);
        r.set_u16(messages::slot(actor, 2), 0x0433);
        BODY.step(r, Some(actor), 80, 0);
        assert_eq!(r.u16(BODY.0 + FRAME), 5);
        assert_eq!(r.u32(BODY.0 + BUDGET), 10);
    });
}

#[test]
fn hold_reads_the_frame_argument_after_publishing_the_flag() {
    run(|r| {
        let actor = Actor::at(ACTOR).unwrap();
        let first = messages::slot(actor, 0);
        let track = Playback(first + 1 - FLAGS);
        r.set_u16(first, 0x0834);
        track.commands(r, actor);
        assert_eq!(r.u16(track.0 + FRAME), u16::from(8 | HOLD));
    });
}

#[test]
fn holding_the_end_repeats_events_and_respects_the_packet_limit() {
    run(|r| {
        descriptor(r, 0, (0, 1), 0, (17 << 10) | 1);
        r.set_u8(TABLE + END_MODE, 2);
        BODY.initialize(r, MODEL, Start::Forward, 0);
        let expected = (0..5).fold(1, |v, i| v | (17 << (1 + 6 * i)));
        assert_eq!(BODY.step(r, None, 701, 0), expected);
        assert_eq!(r.u16(BODY.0 + FRAME), 1);
        assert_eq!(r.u32(BODY.0 + BUDGET), 1);
        let mut events = Events::default();
        events.visit(1, 1);
        events.visit((2 << 10) | 1, 1);
        assert_eq!(events.packet, 2 << 7);
    });
}

#[test]
fn clock_wraps_frames_but_compares_endpoints_in_full_words() {
    run(|r| {
        for start in i16::MIN..=i16::MAX {
            descriptor(r, 0, (start, start), 0, 0);
            for (direction, request) in [(-1, Start::Reverse), (1, Start::Forward)] {
                BODY.initialize(r, MODEL, request, 0);
                let fits = start.checked_add(direction).is_some();
                assert_eq!(BODY.step(r, None, 71, 0), fits as u32);
                assert_eq!(
                    r.u16(BODY.0 + FRAME) as i16,
                    if fits {
                        start
                    } else {
                        start.wrapping_add(direction)
                    }
                );
            }
        }
    })
}

#[test]
fn timing_and_fractional_pose_round_down() {
    for request in [0, 1, 2, 3, u32::MAX, i32::MAX as u32, 0x80000000] {
        let mode = Start::from_request(request);
        assert_eq!(mode == Start::Reverse, request as i32 <= 0);
        assert_eq!(mode == Start::Follow, request == 2);
    }
    for draw in 0..=255 {
        let sample = draw % 64;
        assert_eq!(
            choose(draw),
            u32::from(sample >= 22) + u32::from(sample >= 43)
        );
        for delta in 0..128 {
            let change = (128 - draw as i32) * delta;
            assert_eq!(
                jitter(delta as u32, draw) as i32,
                delta + change.div_euclid(512)
            );
        }
    }
    assert_eq!(sample(7, 4, 32768), 5);
    assert_eq!(sample(4, 7, 32768), 5);
}

#[test]
fn frame_bounds_use_signed_pose_and_radius() {
    run(|r| {
        let shape = ACTOR + 40;
        let table = MODEL + 128;
        r.set_u32(shape, MODEL);
        r.set_u32(MODEL + 52, table);
        let volume = table + 8 - 16;
        r.set_u16(volume + 12, (-3_i16) as u16);
        r.set_u16(volume + 8, 238);
        r.set_u16(volume + 14, 99);
        bounds(r, shape, u32::MAX);
        assert_eq!(r.u32(shape + 64) as i32, -48);
        assert_eq!(r.u16(shape + 68), 238);
        assert_eq!(r.u16(shape + 70), 99);
        r.set_u16(volume + 8, 13);
        bounds(r, shape, u32::MAX);
        assert_eq!(r.u16(shape + 68), 238);
    })
}
