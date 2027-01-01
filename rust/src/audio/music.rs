//! A nine-segment PCM ring retains a single source packet. The queue
//! counts attempted writes, even when the mixer rejected an upload.
use super::{Audio, CENTER, Mix, Mixer, Output, Pool, Slot};

const SEGMENT: u32 = 0x5fc0;
const SEGMENTS: u32 = 9;
const RING: u32 = SEGMENT * SEGMENTS;
const TICKS_PER_SEGMENT: u32 = 515;

fn capacity(available: u32, previous: u32, actual: u32) -> u32 {
    // A one-byte backward step within a segment counts as a full wrap.
    let wrapped = if actual < previous { SEGMENTS } else { 0 };
    let consumed = (actual / SEGMENT)
        .wrapping_sub(previous / SEGMENT)
        .wrapping_add(wrapped);
    available.wrapping_add(consumed).min(SEGMENTS)
}

pub(super) struct Music {
    voice: Option<Slot>,
    packet: u32,
    available: u32,
    write: u32,
    previous: u32,
    ticks_per_segment: u32,
    playing: bool,
    pub volume: u8,
}

impl Music {
    pub const fn new() -> Self {
        Self {
            voice: None,
            packet: 0,
            available: 0,
            write: 0,
            previous: 0,
            ticks_per_segment: 0,
            playing: false,
            volume: 0,
        }
    }
    pub fn open(&mut self, pool: &mut Pool, mixer: &impl Mixer) {
        self.playing = false;
        self.voice = pool.reserve(mixer);
        if let Some(slot) = self.voice {
            let buffer = mixer.create(RING, 2, 8, 14260);
            pool.attach(slot, buffer);
            if buffer == 0 {
                self.free(pool, mixer);
            }
        }
    }
    pub fn free(&mut self, pool: &mut Pool, mixer: &impl Mixer) {
        if let Some(slot) = self.voice.take() {
            pool.stop(mixer, slot);
        }
        self.playing = false;
    }
    fn return_packet(&mut self, cx: &Mix<'_, impl Mixer>) {
        if self.packet != 0 {
            cx.stream.with(|s| s.return_packet(cx.r, self.packet));
            self.packet = 0;
        }
    }
    fn refill(&mut self, cx: &Mix<'_, impl Mixer>, buffer: u32) -> bool {
        self.return_packet(cx);
        if self.available == 0 {
            return false;
        }
        let Some((source, bytes, packet)) = cx.stream.with(|s| s.take_packet(cx.r)) else {
            return false;
        };
        self.packet = packet;
        cx.mixer.upload(cx.r, buffer, self.write, source, bytes);
        self.available -= 1;
        self.write = (self.write + SEGMENT) % RING;
        true
    }
    pub fn start(&mut self, pool: &mut Pool, cx: &Mix<'_, impl Mixer>) -> bool {
        let Some(slot) = self.voice else {
            return false;
        };
        let buffer = pool.buffer(slot);
        if self.playing {
            cx.mixer.stop(buffer);
            self.return_packet(cx);
            self.playing = false;
        }
        self.available = SEGMENTS;
        self.write = 0;
        self.previous = 0;
        self.ticks_per_segment = TICKS_PER_SEGMENT;
        if !self.refill(cx, buffer) {
            return false;
        }
        // Only the first prefill must succeed. Seek and play are best effort.
        self.playing = true;
        self.refill(cx, buffer);
        cx.mixer.rewind(buffer);
        cx.mixer.play(buffer, true);
        pool.levels(
            cx.mixer,
            slot,
            Output::Shared {
                pan: CENTER,
                gain: self.volume,
            },
        );
        true
    }
    pub fn stop(&mut self, pool: &Pool, cx: &Mix<'_, impl Mixer>) {
        if self.playing
            && let Some(slot) = self.voice
        {
            cx.mixer.stop(pool.buffer(slot));
        }
        self.playing = false;
        self.return_packet(cx);
        cx.stream.with(|s| s.release_music(cx.r));
    }
    pub fn tick(&mut self, pool: &Pool, cx: &Mix<'_, impl Mixer>) {
        if !self.playing {
            return;
        }
        let buffer = pool.buffer(self.voice.expect("playing music"));
        if let Some(actual) = cx.mixer.cursor(buffer) {
            self.available = capacity(self.available, self.previous, actual);
            self.previous = actual;
        }
        // A failed cursor query still gives the FIFO a refill attempt.
        self.refill(cx, buffer);
    }
    pub fn queued(&self) -> u32 {
        SEGMENTS
            .wrapping_sub(self.available)
            .wrapping_mul(self.ticks_per_segment)
    }
}

impl Audio {
    pub fn set_music(&mut self, mixer: &impl Mixer, value: i32) {
        self.music.volume = value.clamp(0, 127) as u8;
        if self.music.playing
            && let Some(slot) = self.music.voice
        {
            self.pool.levels(
                mixer,
                slot,
                Output::Shared {
                    pan: CENTER,
                    gain: self.music.volume,
                },
            );
        }
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn all_ring_segment_pairs_and_capacity_clamp() {
        for old in 0..9 {
            for new in 0..9 {
                for i in [0, 1, 12255, 24510, 24511] {
                    for j in [0, 1, 12255, 24510, 24511] {
                        let from = old * 24512 + i;
                        let to = new * 24512 + j;
                        let expected = new + 9 * u32::from(to < from) - old;
                        for free in 0..=9 {
                            assert_eq!(capacity(free, from, to), (free + expected).min(9));
                        }
                    }
                }
            }
        }
        assert_eq!(capacity(u32::MAX, 0, 24512), 0);
        assert_eq!(capacity(0, u32::MAX, 0), 9);
    }
}
