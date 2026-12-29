//! An eight-request radio queue. A finished line may still be resident,
//! so bind the speaker before deciding whether to reuse the current bytes.
use super::{Device, PAUSED, Records, SCREENS, Session, Stream, VOICE, music::Phase};
use crate::{
    actors::Actor,
    mission::phase::{PHASE, PLAY},
};

pub(super) const IMAGE: u8 = 2;
pub(super) const READY: u8 = 4;
pub(super) const FINISHED: u8 = 8;
const SOUND: u8 = 0x10;
pub(super) const PORTRAIT: u8 = 0x20;
const LOADING: u8 = 0x40;
pub(super) const PLAYING: u8 = SOUND | PORTRAIT;
const CAPACITY: u16 = 8;
const TIMEOUT: u32 = 3000;
const MUSIC_READY: u32 = 550;
const VIDEO_FLAGS: u32 = 160;
const VIDEO_STREAM: u32 = 164;

#[derive(Clone, Copy)]
struct Request {
    key: i16,
    actor: Option<u32>,
}

pub(super) struct Speech {
    pub key: u32,
    pub flags: u8,
    pub origin: u32,
    stopped: bool,
    replace: bool,
    deadline: u32,
    requests: [Request; CAPACITY as usize],
    first: u16,
    count: u16,
}

impl Speech {
    pub const fn new() -> Self {
        Self {
            key: 0,
            flags: 0,
            origin: 0,
            stopped: false,
            replace: false,
            deadline: 0,
            requests: [Request {
                key: 0,
                actor: None,
            }; CAPACITY as usize],
            first: 0,
            count: 0,
        }
    }
    pub fn reopen(&mut self) {
        *self = Self {
            origin: self.origin,
            key: u32::MAX,
            ..Self::new()
        };
    }
    pub fn loading(&self) -> bool {
        self.flags & LOADING != 0
    }
    fn idle(&self) -> bool {
        self.flags & (PLAYING | LOADING) == 0
    }
    pub fn release(&mut self, part: u8) {
        self.flags &= !part;
        if self.flags & PLAYING == 0 {
            self.flags |= FINISHED;
        }
    }

    fn put(&mut self, key: u32, actor: Option<u32>, first: bool) -> u32 {
        let index = if first {
            self.first = (self.first + CAPACITY - 1) % CAPACITY;
            self.first
        } else {
            (self.first + self.count) % CAPACITY
        };
        self.requests[index as usize] = Request {
            key: key as i16,
            actor,
        };
        if self.count < CAPACITY {
            self.count += 1;
        }
        u32::from(index)
    }

    fn next(&self) -> Option<Request> {
        (self.count != 0 && self.idle()).then(|| self.requests[usize::from(self.first)])
    }
}

impl Stream {
    pub fn key(&self) -> u32 {
        self.speech.key
    }
    pub fn flags(&self) -> u8 {
        self.speech.flags
    }
    pub fn release_speech(&mut self) {
        self.speech.release(SOUND);
    }
    pub fn media(&mut self, kind: u32) -> u32 {
        if kind == VOICE {
            self.speech.flags |= 1;
            self.buffers.speech
        } else {
            self.speech.flags |= IMAGE;
            self.buffers.image
        }
    }
    pub(super) fn ready(&mut self) {
        self.speech.deadline = 0;
        self.speech.flags = (self.speech.flags & !LOADING) | READY;
        if self.speech.replace {
            self.speech.flags |= FINISHED;
            self.speech.replace = false;
        }
    }

    fn consume(&mut self, r: Records<'_>, key: u32) {
        self.speech.stopped = false;
        self.speech.count = self.speech.count.wrapping_sub(1);
        self.speech.first = (self.speech.first + 1) % CAPACITY;
        if self.speech.flags == LOADING {
            self.reader.seen = false;
            self.reader.stopped = false;
            self.reader.resource = key;
            let offset = self
                .resources
                .wrapping_add(key.wrapping_mul(12))
                .wrapping_add(4);
            self.reader.position = self.reader.data_base.wrapping_add(r.u32(offset));
        }
    }
}

impl Session {
    pub fn interrupt(&self, host: &impl Device) {
        if self.with(|s| core::mem::replace(&mut s.speech.stopped, true)) {
            return;
        }
        host.stop();
        self.with(|s| {
            s.speech.deadline = 0;
            s.speech.replace = false;
            s.speech.flags = (s.speech.flags & !PORTRAIT) | FINISHED;
        });
    }

    pub fn watch(&self, r: Records<'_>, host: &impl Device) {
        let deadline = self.with(|s| {
            s.reap(r);
            s.speech.deadline
        });
        if deadline == 0 || (deadline as i32) >= host.now() as i32 {
            return;
        }
        self.with(|s| s.speech.deadline = 0);
        self.interrupt(host);
        self.with(|s| {
            if s.speech.loading() {
                s.speech.flags = 0;
                s.speech.key = u32::MAX;
            }
        });
        if r.u32(PAUSED) == 0 && self.with(|s| matches!(s.music.phase, Phase::Off | Phase::Speech))
        {
            self.with(|s| s.reader.stopped = true);
            self.resume(host, true);
        }
    }

    pub fn append(&self, r: Records<'_>, host: &impl Device, key: u32) -> u32 {
        if r.u32(PHASE) as i32 > PLAY as i32 || host.movie_volume() == 0 {
            return 0;
        }
        if self.with(|s| s.speech.count >= CAPACITY) {
            return host.movie_volume() as u32;
        }
        self.with(|s| s.speech.put(key, None, false))
    }

    pub fn first(&self, r: Records<'_>, host: &impl Device, key: u32) -> u32 {
        if r.u32(PHASE) as i32 > PLAY as i32 || host.movie_volume() == 0 {
            return 0;
        }
        if self.with(|s| s.speech.count == 0 && s.speech.idle()) {
            return self.append(r, host, key);
        }
        if self.with(|s| s.speech.loading()) {
            self.with(|s| s.speech.replace = true);
        } else {
            self.interrupt(host);
        }
        self.with(|s| s.speech.put(key, None, true))
    }

    pub fn request(
        &self,
        r: Records<'_>,
        host: &impl Device,
        key: u32,
        actor: u32,
        force: bool,
    ) -> bool {
        let queued = self.with(|s| s.speech.count != 0);
        if (!force && (queued || !self.with(|s| s.speech.idle())))
            || r.u32(PHASE) as i32 > PLAY as i32
        {
            return false;
        }
        if queued {
            self.interrupt(host);
        }
        if let Some(actor) = Actor::at(actor).filter(|a| a.class(r) == 34) {
            actor.set_flags(r, actor.flags(r) | 8);
            r.set_u32(SCREENS, r.u32(SCREENS).wrapping_add(1));
            r.set_u8(
                actor.key() + VIDEO_FLAGS,
                r.u8(actor.key() + VIDEO_FLAGS) | 1,
            );
            r.set_u16(actor.key() + VIDEO_STREAM, key as u16);
        }
        self.with(|s| s.speech.put(key, Some(actor), queued));
        true
    }

    pub fn service(&self, r: Records<'_>, host: &impl Device) {
        let Some(request) = self.with(|s| s.speech.next()) else {
            return;
        };
        let key = request.key as u32;
        match request.actor {
            Some(actor) => host.bind(key, actor),
            None => host.bind(u32::MAX, 0),
        }
        if self.with(|s| s.speech.key == key) {
            self.with(|s| s.speech.flags &= !FINISHED);
        } else {
            let phase = self.with(|s| s.music.phase);
            if matches!(phase, Phase::Priming | Phase::Resuming) {
                return;
            }
            if phase != Phase::Off && host.queued() <= MUSIC_READY {
                return;
            }
            self.with(|s| {
                if !matches!(s.music.phase, Phase::Off | Phase::Speech) {
                    s.reader.stopped = true;
                    s.drain(r);
                    s.reap(r);
                    s.music.phase = Phase::Speech;
                }
                s.speech.key = key;
            });
            let deadline = host.now().wrapping_add(TIMEOUT);
            self.with(|s| {
                s.speech.deadline = deadline;
                s.speech.flags = LOADING;
                s.speech.replace = false;
            });
        }
        self.with(|s| s.consume(r, key));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn every_completion_byte_releases_only_the_finished_parts() {
        for value in 0..=u8::MAX {
            for part in [SOUND, PORTRAIT] {
                let mut s = Speech {
                    flags: value,
                    ..Speech::new()
                };
                assert_eq!(s.idle(), value & 112 == 0);
                s.release(part);
                let cleared = value & !part;
                assert_eq!(s.flags, cleared | if cleared & 48 == 0 { 8 } else { 0 });
            }
            let mut stream = Stream::new();
            stream.speech.flags = value;
            stream.ready();
            assert_eq!(stream.flags(), (value & 191) | 4);
        }
    }

    #[test]
    fn full_priority_queue_drops_the_tail_and_reuses_the_wrapped_slot() {
        for head in 0..CAPACITY {
            let mut s = Speech {
                first: head,
                ..Speech::new()
            };
            for i in 0..CAPACITY {
                assert_eq!(
                    s.put(u32::from(i), None, false),
                    u32::from((head + i) % CAPACITY)
                );
            }
            let first = u32::from((head + CAPACITY - 1) % CAPACITY);
            assert_eq!(s.put(0xffff, Some(12), true), first);
            let request = s.next().unwrap();
            assert_eq!((request.key, request.actor), (-1, Some(12)));
            assert_eq!(s.count, CAPACITY);
            for i in 0..CAPACITY - 1 {
                assert_eq!(s.requests[usize::from((head + i) % CAPACITY)].key, i as i16);
            }
        }
    }
}
