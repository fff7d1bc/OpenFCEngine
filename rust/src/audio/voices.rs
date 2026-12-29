//! A voice is in one lane, and optionally in a second queue for a sample
//! with a concurrency limit. The reusable slot and generation travel together.
use super::{
    Mixer,
    bank::{Bank, GROUPS, Sample, VARIANTS},
};

const CAPACITY: usize = 24;
const BONUS: i32 = 100;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(super) enum Kind {
    Spatial,
    Transient,
    Reserved,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(super) struct Slot(pub usize);

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) struct Handle {
    slot: Slot,
    serial: u32,
}

#[derive(Clone, Copy)]
struct Voice {
    sample: Option<Sample>,
    variant: Option<(Sample, usize)>,
    buffer: u32,
    serial: u32,
    score: i32,
    kind: Kind,
    owned: bool,
    requested: u8,
    pan: u8,
}

impl Voice {
    const EMPTY: Self = Self {
        sample: None,
        variant: None,
        buffer: 0,
        serial: 0,
        score: 0,
        kind: Kind::Transient,
        owned: false,
        requested: 255,
        pan: 0,
    };

    fn levels(&mut self, mixer: &impl Mixer, duck: bool, pan: u8, gain: u8) {
        self.pan = pan;
        self.requested = gain;
        if self.buffer != 0 {
            mixer.levels(self.buffer, (gain as i8) >> u32::from(duck), pan as i8);
        }
    }
}

/// Small, fixed queues make ties and the order of displacement explicit.
#[derive(Clone, Copy)]
pub(super) struct Order<const N: usize> {
    entries: [usize; N],
    len: usize,
}

impl<const N: usize> Order<N> {
    pub const EMPTY: Self = Self {
        entries: [0; N],
        len: 0,
    };
    pub fn all(&self) -> &[usize] {
        &self.entries[..self.len]
    }
    pub fn reset(&mut self) {
        self.len = N;
        self.entries = core::array::from_fn(|i| i);
    }
    pub fn insert(&mut self, at: usize, id: usize) {
        self.entries.copy_within(at..self.len, at + 1);
        self.entries[at] = id;
        self.len += 1;
    }
    pub fn remove(&mut self, id: usize) {
        let at = self
            .all()
            .iter()
            .position(|&i| i == id)
            .expect("queued slot");
        self.entries.copy_within(at + 1..self.len, at);
        self.len -= 1;
    }
    pub fn pop(&mut self) -> Option<usize> {
        let id = *self.all().first()?;
        self.remove(id);
        Some(id)
    }
    fn ordered(&mut self, voices: &[Voice; CAPACITY], id: usize) {
        let at = self
            .all()
            .iter()
            .position(|&i| voices[i].score > voices[id].score)
            .unwrap_or(self.len);
        self.insert(at, id);
    }
}

pub(super) struct Pool {
    pub bank: Bank,
    voices: [Voice; CAPACITY],
    free: Order<CAPACITY>,
    lanes: [Order<CAPACITY>; 3],
    groups: [Order<VARIANTS>; GROUPS],
    serial: u32,
    pub duck: bool,
}

pub(super) fn score(gain: u8, priority: u8) -> i32 {
    i32::from(gain) + 16 * i32::from(priority)
}

impl Pool {
    pub const fn new() -> Self {
        Self {
            bank: Bank::new(),
            voices: [Voice::EMPTY; CAPACITY],
            free: Order::EMPTY,
            lanes: [Order::EMPTY; 3],
            groups: [Order::EMPTY; GROUPS],
            serial: 1,
            duck: false,
        }
    }
    pub fn begin(&mut self) {
        self.free.reset();
        self.voices.fill(Voice::EMPTY);
        self.lanes.fill(Order::EMPTY);
        self.duck = false;
        self.forget_samples();
    }
    pub fn forget_samples(&mut self) {
        self.groups.fill(Order::EMPTY);
        self.bank.reset();
    }
    pub fn lane(&self, kind: Kind) -> Order<CAPACITY> {
        self.lanes[kind as usize]
    }
    pub fn hold(&self, slot: Slot) -> Handle {
        Handle {
            slot,
            serial: self.voices[slot.0].serial,
        }
    }
    pub fn resolve(&self, handle: Option<Handle>) -> Option<Slot> {
        let saved = handle?;
        (self.hold(saved.slot) == saved).then_some(saved.slot)
    }
    pub fn buffer(&self, slot: Slot) -> u32 {
        self.voices[slot.0].buffer
    }
    pub fn attach(&mut self, slot: Slot, buffer: u32) {
        self.voices[slot.0].buffer = buffer;
    }
    pub fn own(&mut self, slot: Slot) {
        self.voices[slot.0].owned = true;
    }
    pub fn reserve(&mut self, mixer: &impl Mixer) -> Option<Slot> {
        self.take(mixer, 127, Kind::Reserved, None)
    }
    pub fn take(
        &mut self,
        mixer: &impl Mixer,
        gain: u8,
        kind: Kind,
        sample: Option<Sample>,
    ) -> Option<Slot> {
        let priority = sample.map_or(10, |s| self.bank[s].priority);
        let incoming = score(gain, priority);
        let capped = sample.filter(|s| self.groups[s.0].len >= self.bank[*s].limit);
        let victim = if let Some(s) = capped {
            let &id = self.groups[s.0].all().first()?;
            // Only actor-owned spatial sounds can be displaced by their peers.
            let v = self.voices[id];
            if v.kind != Kind::Transient && !v.owned {
                return None;
            }
            Some(id)
        } else if self.free.len == 0 {
            Some(*self.lanes[Kind::Transient as usize].all().first()?)
        } else {
            None
        };
        if let Some(id) = victim {
            if self.voices[id].score >= incoming {
                return None;
            }
            self.stop(mixer, Slot(id));
        }
        let id = self.free.pop()?;
        // The transient bonus is deliberately absent from the admission test.
        let score = if kind == Kind::Transient {
            incoming + BONUS
        } else {
            incoming
        };
        self.voices[id] = Voice {
            sample,
            kind,
            serial: self.serial,
            score,
            ..Voice::EMPTY
        };
        self.serial = self.serial.wrapping_add(1).max(1);
        let lane = &mut self.lanes[kind as usize];
        if kind == Kind::Transient {
            lane.ordered(&self.voices, id)
        } else {
            lane.insert(0, id)
        }
        if let Some(s) = sample {
            self.groups[s.0].ordered(&self.voices, id);
        }
        Some(Slot(id))
    }
    pub fn strip_bonus(&mut self, slot: Slot) {
        self.voices[slot.0].score -= BONUS;
    }
    pub fn age(&mut self, elapsed: u32) {
        // Age in place. The first transient can cease to be the cheapest.
        for &id in self.lanes[Kind::Transient as usize].all() {
            let score = &mut self.voices[id].score;
            if *score > 0 {
                *score -= elapsed as i32;
            }
        }
    }
    pub fn rescore(&mut self, slot: Slot, score: i32) {
        let v = &mut self.voices[slot.0];
        if v.score == score {
            return;
        }
        v.score = score;
        if let Some(s) = v.sample {
            self.groups[s.0].remove(slot.0);
            self.groups[s.0].ordered(&self.voices, slot.0);
        }
    }
    pub fn stop_sample(&mut self, mixer: &impl Mixer, slot: Slot) {
        let voice = &mut self.voices[slot.0];
        let buffer = core::mem::take(&mut voice.buffer);
        if buffer == 0 {
            return;
        }
        mixer.stop(buffer);
        if let Some((s, i)) = voice.variant {
            let variant = &mut self.bank[s].variants[i];
            if variant.buffer == buffer {
                variant.borrowed = false;
                return;
            }
        }
        mixer.release(buffer);
    }
    pub fn stop(&mut self, mixer: &impl Mixer, slot: Slot) {
        let id = slot.0;
        if self.voices[id].serial == 0 {
            return;
        }
        self.voices[id].serial = 0;
        self.stop_sample(mixer, slot);
        let v = self.voices[id];
        self.lanes[v.kind as usize].remove(id);
        self.free.insert(0, id);
        if let Some(s) = v.sample {
            self.groups[s.0].remove(id);
        }
    }
    pub fn levels(&mut self, mixer: &impl Mixer, slot: Slot, pan: u8, gain: u8) {
        self.voices[slot.0].levels(mixer, self.duck, pan, gain);
    }
    pub fn play(&mut self, mixer: &impl Mixer, s: Sample, slot: Slot, pan: u8, gain: u8) -> bool {
        let group = &mut self.bank[s];
        if group.count == 0 {
            return false;
        }
        // Advance before attempting playback. A failed start consumes the choice.
        group.cursor = (group.cursor + 1) % group.count;
        let variant = &mut group.variants[group.cursor];
        let voice = &mut self.voices[slot.0];
        voice.variant = Some((s, group.cursor));
        voice.pan = pan;
        voice.requested = gain;
        let original = variant.buffer;
        voice.buffer = if variant.borrowed {
            mixer.duplicate(original)
        } else {
            original
        };
        if voice.buffer == 0 {
            return false;
        }
        mixer.rewind(voice.buffer);
        if !mixer.play(voice.buffer, group.looped) {
            return false;
        }
        voice.levels(mixer, self.duck, pan, gain);
        if voice.buffer == original {
            variant.borrowed = true;
        }
        true
    }
    pub fn duck(&mut self, mixer: &impl Mixer, enabled: bool) {
        if !enabled && !self.duck {
            return;
        }
        self.duck = enabled;
        for kind in [Kind::Transient, Kind::Spatial, Kind::Reserved] {
            if enabled && kind == Kind::Transient {
                continue;
            }
            for &id in self.lanes[kind as usize].all() {
                let v = &mut self.voices[id];
                if v.requested != 255 {
                    v.levels(mixer, enabled, v.pan, v.requested);
                }
            }
        }
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    use crate::audio::tests::Sink;

    #[test]
    fn stable_insertion_and_wrapped_serial_preserve_handle_identity() {
        let m = Sink::default();
        let mut p = Pool::new();
        p.begin();
        p.serial = u32::MAX;
        let slot = p.reserve(&m).unwrap();
        let handle = p.hold(slot);
        assert_eq!(handle.serial, u32::MAX);
        p.stop(&m, slot);
        assert_eq!(p.resolve(Some(handle)), None);
        assert_eq!(p.resolve(Some(Handle { slot, serial: 0 })), Some(slot));
        let next = p.reserve(&m).unwrap();
        assert_eq!(p.hold(next).serial, 1);
        assert_eq!(p.resolve(Some(handle)), None);
        let mut voices = [Voice::EMPTY; CAPACITY];
        let mut line = Order::<CAPACITY>::EMPTY;
        let scores = [-1, 0, i32::MAX, i32::MIN, -1, 1];
        for (i, key) in scores.into_iter().enumerate() {
            voices[i].score = key;
            line.ordered(&voices, i);
        }
        assert_eq!(line.all(), &[3, 0, 4, 1, 5, 2]);
    }
    #[test]
    fn full_pool_uses_the_aged_head_before_applying_the_bonus() {
        let m = Sink::default();
        let mut p = Pool::new();
        p.begin();
        let oldest = p.take(&m, 1, Kind::Transient, None).unwrap();
        let cheaper = p.take(&m, 2, Kind::Transient, None).unwrap();
        p.strip_bonus(cheaper);
        for _ in 2..CAPACITY {
            assert!(p.reserve(&m).is_some());
        }
        assert!(p.take(&m, 40, Kind::Transient, None).is_none());
        p.age(61);
        assert!(p.take(&m, 40, Kind::Transient, None).is_none());
        assert_eq!(p.take(&m, 41, Kind::Transient, None), Some(oldest));
        assert_eq!(p.voices[oldest.0].score, 301);
        p.age(300);
        assert_eq!(p.voices[cheaper.0].score, -199);
        p.age(1);
        assert_eq!(p.voices[cheaper.0].score, -199);
    }
}
