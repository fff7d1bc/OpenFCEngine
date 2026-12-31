//! Simulation-side sound. The game clock admits voices and moves sources.
//! The device advances each PCM cursor independently, even during a long frame.
#![forbid(unsafe_code)]
use crate::{
    exclusive::State,
    records::Records,
    stream::{self, Device},
};
use bank::Sample;
use channels::{Channel, PlayerLoop};
use music::Music;
use sources::Sources;
use spatial::{Emitter, Listeners, Output, Point, opposite, origin, player};
use speech::Speech;
use voices::{Kind, Pool, Slot};

mod bank;
mod channels;
mod music;
mod sources;
mod spatial;
mod speech;
#[cfg(test)]
mod tests;
mod voices;

const CENTER: u8 = 64;
use crate::mission::flow::frame::REAL_CLOCK;

/// Leaf operations. The mixer copies uploads before returning and never
/// enters gameplay or borrows a voice across a call.
pub trait Mixer {
    fn open(&self) -> bool;
    fn create(&self, bytes: u32, channels: u32, bits: u32, rate: u32) -> u32;
    fn duplicate(&self, buffer: u32) -> u32;
    fn release(&self, buffer: u32);
    fn upload(&self, r: Records<'_>, buffer: u32, offset: u32, source: u32, bytes: u32) -> bool;
    fn rewind(&self, buffer: u32);
    fn play(&self, buffer: u32, looped: bool) -> bool;
    fn stop(&self, buffer: u32);
    fn levels(&self, buffer: u32, gain: i8, pan: i8);
    /// Apply a local listener's levels, optionally starting the voice. The
    /// desktop publishes both changes together before the next device block.
    fn focused(&self, buffer: u32, start: Option<bool>, levels: Option<(i8, i8)>) -> bool {
        if let Some(looped) = start
            && !self.play(buffer, looped)
        {
            return false;
        }
        let (gain, pan) = levels.unwrap_or((0, CENTER as i8));
        self.levels(buffer, gain, pan);
        true
    }
    fn cursor(&self, buffer: u32) -> Option<u32>;
    fn effects(&self, value: i32);
    fn speaker(&self, buffer: u32);
}

pub struct Mix<'a, M> {
    pub r: Records<'a>,
    pub mixer: &'a M,
    pub stream: &'a stream::Session,
}

pub struct Audio {
    running: bool,
    enabled: bool,
    previous: u32,
    movie: u8,
    listeners: Listeners,
    catalogues: [u32; 2],
    pool: Pool,
    channels: [[Channel; 3]; 2],
    loops: [PlayerLoop; 2],
    sources: Sources,
    speech: Speech,
    music: Music,
}

impl Audio {
    pub const fn new() -> Self {
        Self {
            running: false,
            enabled: false,
            previous: 0,
            movie: 0,
            listeners: Listeners::new(),
            catalogues: [0; 2],
            pool: Pool::new(),
            channels: [[Channel::EMPTY; 3]; 2],
            loops: [PlayerLoop::EMPTY; 2],
            sources: Sources::new(),
            speech: Speech::new(),
            music: Music::new(),
        }
    }
    pub fn effects(&self) -> u8 {
        self.listeners.effects
    }
    pub fn set_effects(&mut self, mixer: &impl Mixer, value: i32) {
        mixer.effects(value);
        self.listeners.effects = value.clamp(0, 127) as u8;
    }
    pub fn set_movie(&mut self, value: i32) {
        self.movie = value.clamp(0, 127) as u8;
    }
    pub fn listener(&mut self, slot: u32, position: crate::geometry::Vec3, heading: u32) {
        self.listeners.set(slot, position, heading);
    }

    /// The caller retains the resource unless a catalogue claims it.
    pub fn release_resource(&mut self, cx: &Mix<'_, impl Mixer>, item: u32) -> bool {
        if !self.running {
            return false;
        }
        let r = cx.r;
        let kind = r.u32(item + 24).to_be_bytes();
        let data = r.u32(item);
        let bytes = r.u32(item + 32);
        if &kind == b"Cshd" && bytes >= 4 && r.readable(data, 2) && r.u16(data) == 4 {
            if let Some(slot) = self.catalogues.iter_mut().find(|x| **x == 0) {
                *slot = item;
                return false;
            }
        } else if &kind == b"Cwav" {
            let key = r.u32(item + 28);
            for book in self.catalogues {
                if book != 0 && self.pool.bank.find(r, cx.mixer, book, key, data, bytes) {
                    break;
                }
            }
        }
        true
    }
    pub fn reset_samples(&mut self, mixer: &impl Mixer) -> [u32; 2] {
        if self.running {
            self.pool.bank.clear(mixer);
        }
        self.pool.forget_samples();
        core::mem::take(&mut self.catalogues)
    }

    fn start(
        &mut self,
        cx: &Mix<'_, impl Mixer>,
        sample: Sample,
        source: Emitter,
        kind: Kind,
        reserved: Option<Slot>,
    ) -> Option<Slot> {
        if self.pool.bank[sample].count == 0 {
            return None;
        }
        let levels = self.listeners.prepare(cx.r, source.point, source.actor)?;
        let slot = match reserved {
            Some(slot) => slot,
            None => self.pool.take(cx.mixer, levels.gain, kind, Some(sample))?,
        };
        let levels = self.listeners.output(cx.r, levels, source);
        if self.pool.play(cx.mixer, sample, slot, levels) {
            return Some(slot);
        }
        if reserved.is_none() {
            self.pool.stop(cx.mixer, slot);
        }
        None
    }
    fn prefix(&mut self, cx: &Mix<'_, impl Mixer>, sample: Sample, source: Emitter) {
        if self.running
            && let Some(prefix) = self.pool.bank[sample].prefix
        {
            self.start(cx, prefix, source, Kind::Transient, None);
        }
    }
    fn play_event(&mut self, cx: &Mix<'_, impl Mixer>, event: u32, actor: u32) -> Option<Slot> {
        let private = matches!(event, 7 | 8 | 13 | 14);
        if !self.running || (private && opposite(cx.r, actor)) {
            return None;
        }
        let sample = self.pool.bank.lookup(event, false)?;
        let source = Emitter {
            point: origin(cx.r, actor),
            actor,
            // Opening or closing one pilot's map also produces a local cue.
            private: private || event == 62,
        };
        self.start(cx, sample, source, Kind::Transient, None)
    }
    pub fn event(&mut self, cx: &Mix<'_, impl Mixer>, event: u32, actor: u32) {
        self.play_event(cx, event, actor);
    }
    pub fn point(&mut self, cx: &Mix<'_, impl Mixer>, event: u32, point: Point) {
        if self.running
            && let Some(sample) = self.pool.bank.lookup(event, false)
        {
            self.start(cx, sample, Emitter::new(point, 0), Kind::Transient, None);
        }
    }

    pub fn begin(&mut self, mixer: &impl Mixer) {
        self.catalogues = [0; 2];
        if !mixer.open() {
            return;
        }
        self.listeners.count = 0;
        self.set_effects(mixer, 127);
        self.set_music(mixer, 127);
        self.set_movie(127);
        self.pool.begin();
        self.sources.reset();
        self.channels = [[Channel::EMPTY; 3]; 2];
        for track in &mut self.loops {
            track.slot = self.pool.reserve(mixer);
            track.requested = false;
        }
        self.enabled = false;
        self.running = true;
        self.speech = Speech::new();
        self.music.open(&mut self.pool, mixer);
    }
    pub fn end(&mut self, cx: &Mix<'_, impl Mixer>) -> [u32; 2] {
        if !self.running {
            return [0; 2];
        }
        self.music.free(&mut self.pool, cx.mixer);
        self.flush(cx, None);
        let books = self.reset_samples(cx.mixer);
        self.running = false;
        books
    }
    fn flush(&mut self, cx: &Mix<'_, impl Mixer>, protected: Option<Slot>) {
        self.enabled = false;
        if protected.is_none() {
            self.stop_speech(cx);
        }
        self.music.stop(&self.pool, cx);
        for slot in 0..2 {
            let actor = player(cx.r, slot);
            if actor != 0 {
                self.sound_loop(cx, 39, actor);
            }
        }
        for kind in [Kind::Transient, Kind::Spatial] {
            for &id in self.pool.lane(kind).all() {
                if protected != Some(Slot(id)) {
                    self.pool.stop(cx.mixer, Slot(id));
                }
            }
        }
    }
    pub fn clear(&mut self, cx: &Mix<'_, impl Mixer>) {
        let keep = self.speech_active() && !self.speech.matches(cx.stream.with(|s| s.key()));
        self.flush(
            cx,
            if keep {
                self.speech.slot(&self.pool)
            } else {
                None
            },
        );
    }
}

fn elapsed(now: u32, previous: u32) -> u32 {
    (now.wrapping_sub(previous) as i32).clamp(0, 300) as u32
}

/// Keep stream callbacks outside the exclusive scene access. A watch or
/// resume can synchronously ask the device to stop or start another voice.
pub struct Bus<'a, M> {
    pub mix: Mix<'a, M>,
    pub scene: &'a State<Audio>,
}
impl<M: Mixer> Bus<'_, M> {
    pub fn with<T>(&self, f: impl FnOnce(&mut Audio, &Mix<'_, M>) -> T) -> T {
        self.scene
            .try_with(|a| f(a, &self.mix))
            .expect("nested audio access")
    }
    pub fn enable(&self, enabled: bool) {
        if enabled {
            self.with(|a, _| a.enabled = true);
            self.mix.stream.resume(self, true);
        } else {
            self.with(|a, cx| a.flush(cx, None));
        }
    }
    pub fn tick(&self, listeners: u32) {
        let Some(delta) = self.with(|a, cx| {
            a.listeners.count = listeners;
            if !a.running {
                return None;
            }
            let now = self.now();
            let delta = elapsed(now, a.previous);
            a.previous = now;
            a.tick_speech(cx, now);
            Some(delta)
        }) else {
            return;
        };
        self.mix.stream.watch(self.mix.r, self);
        self.with(|a, cx| {
            a.tick_channels(cx, delta);
            a.tick_loop(cx);
            a.music.tick(&a.pool, cx);
            a.pool.age(delta);
            a.tick_sources(cx);
        });
    }
}
impl<M: Mixer> Device for Bus<'_, M> {
    fn now(&self) -> u32 {
        self.mix.r.u32(REAL_CLOCK)
    }
    fn movie_volume(&self) -> i32 {
        self.with(|a, _| i32::from(a.movie))
    }
    fn music_volume(&self) -> i32 {
        self.with(|a, _| i32::from(a.music.volume))
    }
    fn queued(&self) -> u32 {
        self.with(|a, _| a.music.queued())
    }
    fn music_start(&self) -> bool {
        self.with(|a, cx| a.running && a.music.start(&mut a.pool, cx))
    }
    fn bind(&self, key: u32, actor: u32) {
        self.with(|a, cx| a.speech.bind(cx.r, key, actor));
    }
    fn stop(&self) {
        self.with(|a, cx| a.stop_speech(cx));
    }
    fn play(&self, key: u32, bytes: u32, data: u32) {
        self.with(|a, cx| {
            if a.load_speech(cx, key, bytes, data) {
                a.start_speech(cx);
            } else {
                // No live voice will signal completion to the stream.
                cx.stream.with(|s| s.release_speech());
            }
        });
    }
}
