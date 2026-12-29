//! PCM ownership and playback on the output device clock. A slot identifies
//! one independent cursor. Duplicates share only the source bytes.
#![forbid(unsafe_code)]
use alloc::vec::Vec;
pub(crate) use resample::Filter;
use resample::{PHASES, Wave};

pub mod device;
mod limiter;
mod resample;
#[cfg(test)]
mod tests;
mod voice;
pub use limiter::Limiter;
use voice::Voice;

pub const RATE: u32 = 44100;
pub const BLOCK: usize = 8192;
const BUFFERS: usize = 256;
const CLICKS: usize = 4;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Format {
    channels: usize,
    width: usize,
    rate: u32,
}
impl Format {
    pub fn new(channels: u32, bits: u32, rate: u32) -> Option<Self> {
        if !(1..=2).contains(&channels) || !matches!(bits, 8 | 16) || rate > 65535 {
            return None;
        }
        Some(Self {
            channels: channels as usize,
            width: bits as usize / 8,
            rate,
        })
    }
    fn block(self) -> usize {
        self.channels * self.width
    }
    pub fn silence(self, bytes: u32) -> Option<Vec<u8>> {
        let mut data = Vec::new();
        data.try_reserve_exact(bytes as usize).ok()?;
        data.resize(bytes as usize, if self.width == 1 { 128 } else { 0 });
        Some(data)
    }
}

struct Sample {
    bytes: Vec<u8>,
    owners: usize,
}
impl Sample {
    const EMPTY: Self = Self {
        bytes: Vec::new(),
        owners: 0,
    };
}

#[derive(Default)]
pub struct Click {
    samples: Vec<i16>,
    next: usize,
}
impl Click {
    pub fn convert(data: &[u8], filter: &Filter<4>) -> Option<Self> {
        if data.is_empty() || data.len() > 6000 {
            return None;
        }
        let wave = Wave {
            data,
            format: Format {
                channels: 1,
                width: 1,
                rate: 11025,
            },
            looping: false,
        };
        let count = data.len() * 4;
        let mut samples = Vec::new();
        samples.try_reserve_exact(count).ok()?;
        for i in 0..count {
            let value = wave.read(filter, i / 4, i % 4, 0);
            samples.push((32768.0 * value) as i16);
        }
        Some(Self { samples, next: 0 })
    }
    fn mix(&mut self, out: &mut [[f32; 2]]) {
        let n = (self.samples.len() - self.next).min(out.len());
        for (&sample, frame) in self.samples[self.next..self.next + n].iter().zip(out) {
            let sample = f32::from(sample) / 32768.0;
            frame[0] += sample;
            frame[1] += sample;
        }
        self.next += n;
    }
}

#[derive(Clone, Copy)]
pub struct Levels {
    pub muted: bool,
    pub speech: i32,
}

#[derive(Default)]
pub struct Counts {
    pub buffers: u32,
    pub active: u32,
    pub bytes: u32,
    pub streams: u32,
    pub groups: [u32; 4],
    pub maxima: [i32; 3],
}

pub struct Mixer {
    filter: Filter<PHASES>,
    samples: [Sample; BUFFERS],
    voices: [Voice; BUFFERS],
    clicks: [Option<Click>; CLICKS],
    stamp: u64,
    frames: usize,
}
impl Mixer {
    pub const fn new() -> Self {
        Self {
            filter: Filter::EMPTY,
            samples: [const { Sample::EMPTY }; BUFFERS],
            voices: [Voice::EMPTY; BUFFERS],
            clicks: [const { None }; CLICKS],
            stamp: 0,
            frames: 0,
        }
    }
    pub fn prepare(&mut self, sine: impl Fn(f64) -> f64, cosine: impl Fn(f64) -> f64) {
        self.filter.initialize(sine, cosine);
    }
    pub fn menu_filter(&self) -> Filter<4> {
        self.filter.menu()
    }
    pub fn queue(&mut self, click: Click) -> i32 {
        let Some(id) = self.clicks.iter().position(Option::is_none) else {
            return -1;
        };
        self.clicks[id] = Some(click);
        id as i32
    }
    pub fn close_click(&mut self, id: i32) {
        if let Some(slot) = self.clicks.get_mut(id as usize) {
            *slot = None;
        }
    }
    fn index(&self, id: u32) -> Option<usize> {
        let index = id.wrapping_sub(1) as usize % BUFFERS;
        let voice = &self.voices[index];
        (voice.id == id && voice.sample.is_some()).then_some(index)
    }
    fn insert(&mut self, mut voice: Voice) -> u32 {
        let Some(i) = self.voices.iter().position(|v| v.sample.is_none()) else {
            return 0;
        };
        let old = self.voices[i].id;
        let next = old.wrapping_add(BUFFERS as u32);
        let id = if old == 0 || next == 0 {
            i as u32 + 1
        } else {
            next
        };
        voice.id = id;
        self.voices[i] = voice;
        self.samples[voice.sample.expect("allocated sample")].owners += 1;
        id
    }
    pub fn create(&mut self, format: Format, bytes: Vec<u8>) -> u32 {
        let Some(source) = self.samples.iter().position(|s| s.owners == 0) else {
            return 0;
        };
        let id = self.insert(Voice {
            sample: Some(source),
            format,
            ..Voice::EMPTY
        });
        if id != 0 {
            self.samples[source].bytes = bytes;
        }
        id
    }
    pub fn duplicate(&mut self, id: u32) -> u32 {
        let Some(i) = self.index(id) else {
            return 0;
        };
        self.insert(Voice {
            playing: false,
            mixed: false,
            position: 0.0,
            ..self.voices[i]
        })
    }
    pub fn release(&mut self, id: u32) {
        let Some(i) = self.index(id) else {
            return;
        };
        let source = self.voices[i].sample.take().expect("live sample");
        let sample = &mut self.samples[source];
        sample.owners -= 1;
        if sample.owners == 0 {
            sample.bytes = Vec::new();
        }
    }
    pub fn upload(&mut self, id: u32, offset: u32, bytes: &[u8]) -> bool {
        let Some(i) = self.index(id) else {
            return false;
        };
        let source = self.voices[i].sample.expect("live sample");
        let data = &mut self.samples[source].bytes;
        let offset = offset as usize;
        if offset >= data.len() || bytes.len() > data.len() {
            return false;
        }
        let first = bytes.len().min(data.len() - offset);
        data[offset..offset + first].copy_from_slice(&bytes[..first]);
        data[..bytes.len() - first].copy_from_slice(&bytes[first..]);
        true
    }
    pub fn rewind(&mut self, id: u32) -> bool {
        let Some(i) = self.index(id) else {
            return false;
        };
        self.voices[i].position = 0.0;
        self.voices[i].mixed = false;
        true
    }
    pub fn play(&mut self, id: u32, looping: bool) -> bool {
        let Some(i) = self.index(id) else {
            return false;
        };
        let v = &mut self.voices[i];
        if !v.playing {
            v.mixed = false;
        }
        v.playing = true;
        v.looping = looping;
        true
    }
    pub fn stop(&mut self, id: u32) {
        if let Some(i) = self.index(id) {
            self.voices[i].playing = false;
        }
    }
    pub fn levels(&mut self, id: u32, gain: u32, pan: u32, power: impl Fn(f32) -> f32) -> bool {
        let Some(i) = self.index(id) else {
            return false;
        };
        self.voices[i].set_levels(gain, pan, power);
        true
    }
    // Both operations run under the device mutex. A duplicate inherits the
    // original's levels and must never play a block with the wrong pilot's mix.
    #[cfg(any(test, not(feature = "module-tests")))]
    pub fn focused(
        &mut self,
        id: u32,
        start: Option<bool>,
        levels: Option<(i8, i8)>,
        power: impl Fn(f32) -> f32,
    ) -> bool {
        if let Some(looped) = start
            && !self.play(id, looped)
        {
            return false;
        }
        let Some(i) = self.index(id) else {
            return false;
        };
        let voice = &mut self.voices[i];
        if let Some((gain, pan)) = levels {
            voice.set_levels(gain as u32, pan as u32, power);
        } else {
            // Ordinary volume zero is only -16.66 dB. Keep a silent voice's
            // PCM clock running so it can re-enter range without restarting.
            voice.volume = -10000;
            voice.gains = [0.0; 2];
        }
        true
    }
    pub fn speaker(&mut self, id: u32) {
        if let Some(i) = self.index(id) {
            self.voices[i].speech = true;
        }
    }
    pub fn cursor(&self, id: u32, clock: impl FnOnce() -> (u64, u64)) -> Option<u32> {
        let voice = &self.voices[self.index(id)?];
        let bytes = self.samples[voice.sample?].bytes.len();
        Some(voice.cursor(bytes, self.stamp, self.frames, clock))
    }

    /// The callback owns the sum buffer. No allocation, release, or message
    /// delivery occurs here. Slot order fixes the order of float additions.
    pub fn mix(
        &mut self,
        first: usize,
        out: &mut [[f32; 2]],
        levels: Levels,
        clock: impl FnOnce() -> u64,
    ) {
        for voice in &mut self.voices {
            if let Some(source) = voice.sample
                && voice.playing
            {
                let data = &self.samples[source].bytes;
                voice.mix(data, &self.filter, first, out, levels);
            }
        }
        if first == 0 {
            self.stamp = clock();
        }
        self.frames = first + out.len();
        for click in self.clicks.iter_mut().flatten() {
            click.mix(out);
        }
    }
    pub fn counts(&self) -> Counts {
        let mut counts = Counts {
            maxima: [-10001; 3],
            ..Counts::default()
        };
        for v in &self.voices {
            let Some(source) = v.sample else {
                continue;
            };
            counts.buffers += 1;
            counts.bytes = counts
                .bytes
                .wrapping_add(self.samples[source].bytes.len() as u32);
            if !v.playing {
                continue;
            }
            counts.active += 1;
            let group = match (v.format.channels, v.format.width, v.format.rate) {
                (2, 1, 14260) => 1,
                _ if v.speech => 2,
                (1, 2, _) => 0,
                _ => 3,
            };
            counts.groups[group] += 1;
            if let Some(peak) = counts.maxima.get_mut(group) {
                *peak = (*peak).max(v.volume);
            }
        }
        counts.streams = self.clicks.iter().flatten().count() as u32;
        counts
    }
    pub fn shutdown(&mut self) {
        for voice in &mut self.voices {
            voice.sample = None;
        }
        for sample in &mut self.samples {
            *sample = Sample::EMPTY;
        }
        for click in &mut self.clicks {
            *click = None;
        }
        self.frames = 0;
    }
}
