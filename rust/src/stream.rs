//! An archive alternates between mission data, a music track and keyed
//! radio clips. The device may return a packet or release a voice from
//! inside a start or stop call. Hold the stream only between device calls.
#![forbid(unsafe_code)]
use crate::{exclusive::State, records::Records};
#[cfg(any(test, not(feature = "module-tests")))]
pub mod loading;
mod music;
pub mod portrait;
pub mod reader;
mod speech;
#[cfg(test)]
mod tests;

use music::Music;
use reader::Reader;
use speech::Speech;

pub const MAX_PATH: usize = 264;
pub const VOICE: u32 = 5;
use crate::mission::phase::PAUSED;
pub(crate) const SCREENS: u32 = 0x511c10;

pub trait Device {
    fn now(&self) -> u32;
    fn movie_volume(&self) -> i32;
    fn music_volume(&self) -> i32;
    fn queued(&self) -> u32;
    fn music_start(&self) -> bool;
    fn bind(&self, key: u32, actor: u32);
    fn stop(&self);
    fn play(&self, key: u32, bytes: u32, data: u32);
}

pub struct Buffers {
    pub speech: u32,
    pub image: u32,
    pub nodes: u32,
}

pub struct Stream {
    pub reader: Reader,
    pub buffers: Buffers,
    pub mission: [u8; MAX_PATH],
    pub resources: u32,
    music: Music,
    speech: Speech,
    loaded: u16,
    total: u16,
    converted: bool,
}

impl Stream {
    const fn new() -> Self {
        Self {
            reader: Reader::closed(),
            buffers: Buffers {
                speech: 0,
                image: 0,
                nodes: 0,
            },
            mission: [0; MAX_PATH],
            resources: 0,
            music: Music::new(),
            speech: Speech::new(),
            loaded: 0,
            total: 0,
            converted: false,
        }
    }

    pub fn open(&mut self, r: Records<'_>, pool: u32, buffers: Buffers, archive: u32) {
        self.buffers = buffers;
        r.set_u32(SCREENS, 0);
        // Keep the last portrait origin across mission transitions. The
        // new origin appears only when the first picture becomes playable.
        self.speech.reopen();
        self.resources = 0;
        self.reader = Reader::open(r, pool);
        self.music = Music::new();
        self.reset_progress();
        self.mission.fill(0);
        for (i, output) in self.mission.iter_mut().enumerate() {
            let byte = r.u8(archive + i as u32);
            if byte == 0 {
                return;
            }
            *output = byte;
        }
        self.mission[0] = 0;
    }

    pub fn close(&mut self) -> Buffers {
        self.reader = Reader::closed();
        self.music.reset_track();
        core::mem::replace(
            &mut self.buffers,
            Buffers {
                speech: 0,
                image: 0,
                nodes: 0,
            },
        )
    }

    pub fn delivered(&mut self) {
        self.loaded = self.loaded.wrapping_add(1);
    }
    pub fn reset_progress(&mut self) {
        self.total = u16::MAX;
        self.loaded = 0;
        self.music.reset_track();
        self.reader.data_base = 0;
    }
    pub fn progress(&self) -> u32 {
        match self.total {
            0 | u16::MAX => 0,
            n => u32::from(self.loaded) * 1024 / u32::from(n),
        }
    }
}

pub struct Session(State<Stream>);
impl Session {
    pub const fn new() -> Self {
        Self(State::new(Stream::new()))
    }
    pub fn with<T>(&self, f: impl FnOnce(&mut Stream) -> T) -> T {
        self.0.try_with(f).expect("nested stream access")
    }
}
