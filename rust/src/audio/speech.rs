//! Radio playback is issued separately from loading. A delayed line must
//! still identify the same actor generation when it reaches the mixer.
use super::{Audio, CENTER, Kind, Mix, Mixer, Pool, REAL_CLOCK, Records, Slot, voices::Handle};
use crate::actors::{Actor, ActorIdentity};

const UNBOUND: u32 = u32::MAX;

fn current(end: u32, now: u32) -> bool {
    (end as i32) >= now as i32 && (end as i32) <= now.wrapping_add(3000) as i32
}
fn duration(bytes: u32) -> u32 {
    let ticks = bytes.wrapping_mul(300) as i32 / 22050;
    if ticks > 3000 { 2100 } else { ticks as u32 }
}

/// A positional request stays positional even after its speaker disappears.
/// Only an unbound radio clip may play globally and duck other sounds.
#[derive(Clone, Copy, Eq, PartialEq)]
struct SpatialLine {
    key: u32,
    speaker: Option<ActorIdentity>,
}

pub(super) struct Speech {
    bound: Option<SpatialLine>,
    /// Hold on to the original speaker if the same clip gets bound again.
    loaded: Option<SpatialLine>,
    end: u32,
    duration: u32,
    handle: Option<Handle>,
    active: bool,
}
impl Speech {
    pub const fn new() -> Self {
        Self {
            bound: None,
            loaded: None,
            end: 0,
            duration: 0,
            handle: None,
            active: false,
        }
    }
    pub fn bind(&mut self, r: Records<'_>, key: u32, actor: u32) {
        self.bound = (key != UNBOUND).then(|| SpatialLine {
            key,
            speaker: Actor::at(actor).map(|actor| actor.identity(r)),
        });
    }
    pub fn matches(&self, key: u32) -> bool {
        self.bound.is_some_and(|line| line.key == key)
    }
    pub fn slot(&self, pool: &Pool) -> Option<Slot> {
        pool.resolve(self.handle)
    }
    fn release(&mut self, pool: &mut Pool, mixer: &impl Mixer) {
        if let Some(slot) = self.slot(pool) {
            pool.stop(mixer, slot);
            self.handle = None;
        }
    }
}

impl Audio {
    pub fn speech_active(&self) -> bool {
        self.speech.active
    }
    pub(super) fn stop_speech(&mut self, cx: &Mix<'_, impl Mixer>) {
        self.speech.active = false;
        // Radio lowers the mix before the device can accept or reject play.
        if self.speech.loaded.is_none() {
            self.pool.duck(cx.mixer, false);
        }
        self.speech.release(&mut self.pool, cx.mixer);
        self.speech.end = 0;
        cx.stream.with(|s| s.release_speech());
    }
    fn place_speaker(&self, cx: &Mix<'_, impl Mixer>, slot: Slot) -> bool {
        let speech = &self.speech;
        let Some(line) = speech.loaded else {
            return false;
        };
        if speech.bound != Some(line) {
            return false;
        }
        let Some(actor) = line.speaker.and_then(|id| id.resolve(cx.r)) else {
            return false;
        };
        self.listeners.speech(cx, actor.key(), self.pool.duck).send(
            cx.mixer,
            self.pool.buffer(slot),
            false,
            None,
        );
        true
    }
    pub(super) fn tick_speech(&mut self, cx: &Mix<'_, impl Mixer>, now: u32) {
        let expired = if self.speech.end == 0 {
            self.speech.active
        } else {
            !current(self.speech.end, now)
        };
        if expired {
            self.stop_speech(cx);
        }
        if self.running
            && self.speech.active
            && self.speech.loaded.is_some()
            && !self
                .speech
                .slot(&self.pool)
                .is_some_and(|s| self.place_speaker(cx, s))
        {
            self.stop_speech(cx);
        }
    }
    pub(super) fn load_speech(
        &mut self,
        cx: &Mix<'_, impl Mixer>,
        key: u32,
        bytes: u32,
        data: u32,
    ) -> bool {
        if !self.running {
            return false;
        }
        if self.speech.active {
            self.stop_speech(cx);
        }
        self.speech.end = 0;
        let Some(slot) = self.pool.take(cx.mixer, 127, Kind::Spatial, None) else {
            return false;
        };
        self.speech.handle = Some(self.pool.hold(slot));
        self.speech.loaded = self.speech.bound.filter(|line| line.key == key);
        let buffer = cx.mixer.create(bytes, 1, 8, 22050);
        self.pool.attach(slot, buffer);
        if buffer != 0 {
            cx.mixer.speaker(buffer);
            if cx.mixer.upload(cx.r, buffer, 0, data, bytes) {
                self.speech.duration = duration(bytes);
                return true;
            }
        }
        self.speech.release(&mut self.pool, cx.mixer);
        false
    }
    pub(super) fn start_speech(&mut self, cx: &Mix<'_, impl Mixer>) -> bool {
        let Some(slot) = self.speech.slot(&self.pool) else {
            return self.speech.active;
        };
        let buffer = self.pool.buffer(slot);
        cx.mixer.rewind(buffer);
        if self.speech.loaded.is_some() {
            if !self.place_speaker(cx, slot) {
                self.stop_speech(cx);
                return false;
            }
        } else {
            let gain = (self.movie + (self.movie >> 1)).min(127);
            if self.movie != 0 {
                self.pool.duck(cx.mixer, true);
            }
            cx.mixer.levels(buffer, gain as i8, CENTER as i8);
        }
        if !cx.mixer.play(buffer, false) {
            self.stop_speech(cx);
            return false;
        }
        self.speech.active = true;
        self.speech.end = cx.r.u32(REAL_CLOCK).wrapping_add(self.speech.duration);
        true
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn signed_endpoints_and_duration_limit() {
        for t in -4000_i32..4000 {
            let now = t as u32;
            assert!(!current(now.wrapping_sub(1), now));
            assert!(current(now, now));
            assert!(current(now.wrapping_add(3000), now));
            assert!(!current(now.wrapping_add(3001), now));
        }
        for end in [0, 0x80000000] {
            assert!(!current(end, i32::MAX as u32));
        }
        assert_eq!(duration(220500), 3000);
        assert_eq!(duration(220574), 2100);
        assert_eq!(duration(u32::MAX), 0);
    }
}
