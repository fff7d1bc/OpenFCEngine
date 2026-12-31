use super::*;
use super::{
    reader::{CHUNK, Queue, STRIDE, Stage},
    speech::{FINISHED, IMAGE, PLAYING, PORTRAIT, READY},
};
use crate::{
    actors::CLOCK,
    mission::phase::{PHASE, PLAY},
    records::fixture,
};
use core::cell::Cell;

const ARCHIVE: u32 = 0x491000;
const TABLE: u32 = 0x492000;
const VOICE_BUFFER: u32 = 0x493000;
const PORTRAIT_BUFFER: u32 = 0x494000;
const OWNER: u32 = 0x496000;
const POOL: u32 = 0x4a0000;
const PACKET: u32 = POOL + 16;

struct Audio<'a> {
    stream: &'a Session,
    records: Records<'a>,
    now: Cell<u32>,
    queued: Cell<u32>,
    bindings: Cell<u32>,
    last_binding: Cell<Option<(u32, u32)>>,
    starts: Cell<u32>,
    change_on_bind: Cell<bool>,
    start_ok: Cell<bool>,
}

impl Device for Audio<'_> {
    fn now(&self) -> u32 {
        self.now.get()
    }
    fn movie_volume(&self) -> i32 {
        17
    }
    fn music_volume(&self) -> i32 {
        16
    }
    fn queued(&self) -> u32 {
        self.queued.get()
    }
    fn music_start(&self) -> bool {
        self.starts.set(self.starts.get() + 1);
        // Upload can return both retained packets before the call exits.
        if self.start_ok.get() {
            for _ in 0..2 {
                let (_, bytes, packet) = self.stream.with(|s| s.take_packet(self.records)).unwrap();
                assert_eq!(bytes, 36);
                self.stream.with(|s| s.return_packet(self.records, packet));
            }
        }
        self.start_ok.get()
    }
    fn bind(&self, key: u32, actor: u32) {
        self.last_binding.set(Some((key, actor)));
        self.bindings.set(self.bindings.get() + 1);
        if self.change_on_bind.get() {
            self.stream.with(|s| {
                s.speech.key = 2;
                s.speech.flags |= 1;
            });
        }
    }
    fn stop(&self) {
        self.stream.with(Stream::release_speech);
    }
    fn play(&self, key: u32, bytes: u32, data: u32) {
        assert_eq!((key, bytes, data), (2, 32, VOICE_BUFFER + 52));
        assert_eq!(self.stream.with(|s| s.flags()) & PLAYING, PLAYING);
        self.starts.set(self.starts.get() + 1);
        self.records.set_u32(CLOCK, 1000);
    }
}

fn visit(check: impl FnOnce(Records<'_>, &Session, &Audio<'_>)) {
    fixture(0x480000, 0xa0000, |r| {
        let stream = Session::new();
        let host = Audio {
            stream: &stream,
            records: r,
            now: Cell::new(75),
            queued: Cell::new(551),
            bindings: Cell::new(0),
            last_binding: Cell::new(None),
            starts: Cell::new(0),
            change_on_bind: Cell::new(false),
            start_ok: Cell::new(true),
        };
        r.set_u32(PHASE, PLAY);
        r.set_u32(TABLE + 28, 200);
        r.set_u32(VOICE_BUFFER, VOICE_BUFFER + 48);
        r.set_u32(VOICE_BUFFER + 48, 32);
        r.set_u32(PORTRAIT_BUFFER, PORTRAIT_BUFFER + 48);
        r.set_u32(PORTRAIT_BUFFER + 48, 2);
        r.write_bytes(ARCHIVE, b"mission\0");
        stream.with(|s| {
            s.open(
                r,
                POOL,
                Buffers {
                    speech: VOICE_BUFFER,
                    image: PORTRAIT_BUFFER,
                    nodes: OWNER,
                },
                ARCHIVE,
            );
            s.resources = TABLE;
        });
        check(r, &stream, &host)
    })
}

#[test]
fn all_four_fifo_heads_hold_a_full_run_without_overwrite() {
    for head in 0..4 {
        for count in 0..=4 {
            let mut queue = Queue::empty();
            for _ in 0..head {
                assert!(queue.offer(9));
                assert_eq!(queue.take(), Some(9));
            }
            for i in 1..=count {
                assert!(queue.offer(i));
            }
            if count == 4 {
                assert!(!queue.offer(99));
            }
            for i in 1..=count {
                assert_eq!(queue.take(), Some(i));
            }
            assert_eq!(queue.take(), None);
        }
    }
}

#[test]
fn partial_completion_at_exact_eof_leaves_the_preceding_suffix() {
    visit(|r, s, _| {
        s.with(|s| {
            let reader = &mut s.reader;
            let first = POOL + 3 * STRIDE;
            let second = first - STRIDE;
            r.set_u8(second + 16 + 7, 0xa5);
            reader.length = CHUNK + 7;
            reader.replenish(r);
            assert_eq!(
                reader.submit(r),
                Some(reader::Read {
                    offset: 0,
                    bytes: 4 * CHUNK
                })
            );
            assert!(reader.busy());
            reader.complete(r, &vec![0x45; CHUNK as usize + 7]);
            assert!(!reader.busy());
            assert_eq!(
                (reader.position, reader.ready(), reader.stage),
                (CHUNK + 7, 2, Stage::Shared)
            );
            assert_eq!(r.u8(second + 16 + 6), 0x45);
            assert_eq!(r.u8(second + 16 + 7), 0xa5);
            assert_eq!(reader.deliver(r, 0), 0);
            assert_eq!(reader.deliver(r, 1), 1);
            assert_eq!(reader.output(), first);
            assert_eq!(reader.deliver(r, 4), 1);
            assert_eq!(r.u32(first), second);
        })
    });
}

#[test]
fn stale_seek_recycles_before_checking_eof_and_wraps_the_byte_position() {
    visit(|r, s, _| {
        s.with(|s| {
            let reader = &mut s.reader;
            reader.length = CHUNK - 1;
            reader.replenish(r);
            reader.submit(r).unwrap();
            reader.position = u32::MAX;
            reader.complete(r, &vec![7; CHUNK as usize]);
            assert_eq!(reader.ready(), 0);
            assert!(!reader.stopped);
            assert_eq!(
                reader.submit(r),
                Some(reader::Read {
                    offset: u32::MAX,
                    bytes: 3 * CHUNK
                })
            );
            reader.complete(r, &vec![2; CHUNK as usize]);
            assert!(reader.switching());
            assert_eq!(reader.position, CHUNK - 1);
            reader.switch(5);
            assert_eq!(reader.stage, Stage::Mission);
            reader.replenish(r);
            reader.submit(r).unwrap();
            reader.discard();
            assert!(!reader.busy());
        })
    });
}

#[test]
fn held_head_returns_only_after_its_successors() {
    visit(|r, s, _| {
        s.with(|s| {
            let reader = &mut s.reader;
            reader.length = 3 * CHUNK;
            reader.replenish(r);
            reader.submit(r).unwrap();
            reader.complete(r, &vec![0; 3 * CHUNK as usize]);
            reader.deliver(r, 4);
            for i in (1..=3).rev() {
                let node = POOL + i * STRIDE;
                reader.retain(r, node, node + 16);
                reader.advance(r, node);
            }
            // All three arrive together. Sweep successors before the head.
            for i in 1..=2 {
                r.set_u32(POOL + i * STRIDE + 12, 0);
            }
            reader.release(r, POOL + 3 * STRIDE + 16);
            assert_eq!(r.u32(POOL + 2 * STRIDE), POOL + STRIDE);
            assert_eq!(r.u32(POOL + STRIDE), POOL + 3 * STRIDE);
            assert_eq!(r.u32(POOL + 3 * STRIDE), 0);
            assert_eq!(s.close().nodes, OWNER);
            s.reader.release(r, 0);
        })
    });
}

#[test]
fn progress_and_inks_survive_the_transition_independently() {
    visit(|r, s, _| {
        s.with(|s| {
            assert_eq!(&s.mission[..8], b"mission\0");
            r.set_u8(0x511ee0, 1);
            r.set_u16(0x48b2b0, 0x431f);
            s.colours(r);
            s.colours(r);
            assert_eq!(r.u16(0x48b2b0), 0x861f);
            s.delivered();
            s.total = 4;
            assert_eq!(s.progress(), 256);
            s.reset_progress();
            assert_eq!(s.progress(), 0);
        })
    });
}

fn track(r: Records<'_>, s: &Session, host: &Audio<'_>) {
    r.set_u32(PACKET, u32::from_be_bytes(*b"CTRL"));
    r.set_u32(PACKET + 12, 10);
    r.set_u32(PACKET + 16, 64);
    r.set_u32(PACKET + 20, 100);
    s.packet(r, host, POOL, PACKET);
    s.with(|s| s.reader.stopped = true);
    s.resume(host, true);
    assert_eq!(s.with(|s| s.reader.position), 164);
    for i in 0..2 {
        let at = PACKET + 64 * i;
        r.set_u32(at, u32::from_be_bytes(*b"MSIC"));
        r.set_u32(at + 4, 64);
        r.set_u16(at + 20, 2);
        r.set_u16(at + 22, i as u16);
        s.packet(r, host, POOL, at);
    }
}

#[test]
fn successful_and_failed_prefill_acknowledge_only_on_the_next_watch() {
    for ok in [true, false] {
        visit(|r, s, host| {
            host.start_ok.set(ok);
            track(r, s, host);
            assert_eq!(host.starts.get(), 1);
            assert_eq!(r.u32(POOL + 12), 2);
            assert!(s.with(|s| s.take_packet(r)).is_none());
            s.watch(r, host);
            assert_eq!(r.u32(POOL + 12), 0);
        })
    }
}

#[test]
fn changing_the_resident_key_on_bind_skips_a_new_music_seek() {
    visit(|r, s, host| {
        track(r, s, host);
        host.starts.set(0);
        host.queued.set(550);
        s.with(|s| s.speech.flags = READY | FINISHED);
        assert_eq!(s.append(r, host, 2), 0);
        s.service(r, host);
        assert_eq!(host.bindings.get(), 1);
        assert_eq!(host.last_binding.get(), Some((u32::MAX, 0)));
        assert_eq!(s.with(|s| s.key()), u32::MAX);
        host.change_on_bind.set(true);
        s.service(r, host);
        assert_eq!(s.with(|s| (s.flags(), s.reader.position)), (READY | 1, 164));
        for _ in 0..2 {
            assert_eq!(s.radio_frame(r, host), 0);
        }
        assert_eq!(host.starts.get(), 1);
        s.with(Stream::release_speech);
        assert_eq!(s.with(|s| s.flags()), READY | FINISHED | 1);
    })
}

#[test]
fn a_music_refill_cannot_transfer_a_line_to_the_new_occupant() {
    visit(|r, s, host| {
        track(r, s, host);
        host.queued.set(550);
        let id = OWNER + crate::actors::fields::ID;
        r.set_u32(id, 17);
        assert!(s.request(r, host, 2, OWNER, false));
        s.service(r, host);
        assert_eq!(host.last_binding.get(), Some((2, OWNER)));
        assert_eq!(s.with(|s| s.key()), u32::MAX);

        r.set_u32(id, 0x10011);
        host.queued.set(551);
        s.service(r, host);
        assert_eq!(host.last_binding.get(), Some((2, 0)));
        // The archive data starts at 100. Clip 2 is 200 bytes into it.
        assert_eq!(s.with(|s| (s.key(), s.reader.position)), (2, 100 + 200));
        s.service(r, host);
        assert_eq!(host.bindings.get(), 2);
    });
}

#[test]
fn portrait_clock_starts_after_playback_and_waits_for_both_parts() {
    visit(|r, s, host| {
        r.set_u8(OWNER + 22, 34);
        assert!(s.request(r, host, 2, OWNER, false));
        assert_eq!((r.u32(SCREENS), r.u16(OWNER + 164)), (1, 2));
        s.service(r, host);
        assert_eq!(host.last_binding.get(), Some((2, OWNER)));
        assert_eq!(s.with(|s| s.reader.position), 200);
        s.with(|s| {
            assert_eq!(s.media(VOICE), VOICE_BUFFER);
            assert_eq!(s.media(6), PORTRAIT_BUFFER);
        });
        s.finish_media(r, host, PORTRAIT_BUFFER, 6);
        s.finish_media(r, host, VOICE_BUFFER, VOICE);
        assert_eq!(s.with(|s| s.palette(r)), PORTRAIT_BUFFER + 52);
        let frame = PORTRAIT_BUFFER + 48 + 516;
        assert_eq!(s.radio_frame(r, host), frame);
        assert_eq!(s.with(|s| s.frame_start()), 970);
        s.with(Stream::release_speech);
        assert_eq!(s.with(|s| s.flags()), 1 | READY | IMAGE | PORTRAIT);
        r.set_u32(CLOCK, 1030);
        assert_eq!(s.radio_frame(r, host), frame + 3072);
        r.set_u32(CLOCK, 1060);
        assert_eq!(s.radio_frame(r, host), 0);
        assert_eq!(s.with(|s| s.flags()), 1 | READY | IMAGE | FINISHED);
    })
}

#[test]
fn replacement_while_loading_keeps_the_old_voice_silent() {
    visit(|r, s, host| {
        s.append(r, host, 2);
        s.service(r, host);
        assert!(!s.request(r, host, 1, OWNER, false));
        // A priority line takes the released queue slot again.
        assert_eq!(s.first(r, host, 2), 0);
        s.finish_media(r, host, VOICE_BUFFER, VOICE);
        assert_eq!(s.radio_frame(r, host), 0);
        assert_eq!(host.starts.get(), 0);
        s.service(r, host);
        assert_eq!(s.radio_frame(r, host), 0);
        assert_eq!(host.starts.get(), 1);
    })
}

#[test]
fn deadline_is_inclusive_and_signed() {
    visit(|r, s, host| {
        host.now.set(u32::MAX - 1000);
        s.append(r, host, 2);
        s.service(r, host);
        host.now.set(1999);
        s.watch(r, host);
        assert_eq!(s.with(|s| s.key()), 2);
        host.now.set(2000);
        s.watch(r, host);
        assert_eq!(s.with(|s| (s.flags(), s.key())), (0, u32::MAX));
    })
}

#[test]
fn two_requests_for_one_video_screen_leave_no_hud_suppression() {
    use crate::actors::{Actor, fields, interactions::screen};
    use crate::stream::portrait::{RADIO_FRAME, RADIO_STREAM};

    visit(|r, s, host| {
        let body = Actor::at(OWNER).unwrap();
        r.set_u8(OWNER + fields::CLASS, 34);
        r.set_u32(OWNER + fields::ID, 17);
        assert!(s.request(r, host, 2, OWNER, false));
        assert_eq!(r.u32(SCREENS), 1);
        assert!(s.request(r, host, 2, OWNER, true));
        assert!(screen::visible(r, body));

        // Both requests play. The second uses the resident portrait and voice.
        for turn in 0..2 {
            s.service(r, host);
            if turn == 0 {
                s.with(|s| s.media(6));
                s.with(|s| s.media(VOICE));
                s.finish_media(r, host, PORTRAIT_BUFFER, 6);
                s.finish_media(r, host, VOICE_BUFFER, VOICE);
            }
            r.set_u32(RADIO_STREAM, s.with(|s| s.key()));
            r.set_u32(RADIO_FRAME, s.radio_frame(r, host));
            assert_ne!(r.u32(RADIO_FRAME), 0);
            screen::tick_video(r, body);
            s.with(Stream::release_speech);
            r.set_u32(CLOCK, 1060);
            r.set_u32(RADIO_FRAME, s.radio_frame(r, host));
            assert_eq!(r.u32(RADIO_FRAME), 0);
            screen::tick_video(r, body);
        }
        assert_eq!(host.starts.get(), 2);
        assert!(!screen::visible(r, body));
        assert_eq!(
            r.u32(SCREENS),
            0,
            "inactive screen still hides HUD portraits"
        );
    });
}
