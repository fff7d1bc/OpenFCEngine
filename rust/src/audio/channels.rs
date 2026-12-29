//! Three short repeat channels and one reserved engine loop per player.
//! In a one-listener game the opposite player's sources follow the actor.
use super::{
    Audio, Emitter, Kind, Mix, Mixer, Point, Sample, Slot, origin, player,
    spatial::{position, selected, side},
    voices::Handle,
};

const LIFETIME: u32 = 30;

#[derive(Clone, Copy)]
pub(super) struct Channel {
    remaining: u32,
    deferral: u32,
    sample: Sample,
    handle: Option<Handle>,
}
impl Channel {
    pub const EMPTY: Self = Self {
        remaining: 0,
        deferral: 0,
        sample: Sample(0),
        handle: None,
    };
    fn refresh(&mut self) {
        self.remaining = LIFETIME;
        self.deferral = 1;
    }
    fn expired(&mut self, elapsed: u32) -> bool {
        if self.remaining == 0 {
            return false;
        }
        if self.deferral > 0 {
            self.deferral -= 1;
            return false;
        }
        self.remaining = self.remaining.wrapping_sub(elapsed);
        if self.remaining as i32 <= 0 {
            self.remaining = 0;
            true
        } else {
            false
        }
    }
}
#[derive(Clone, Copy)]
pub(super) struct PlayerLoop {
    pub slot: Option<Slot>,
    pub requested: bool,
    playing: bool,
    selector: u32,
    event: u32,
}
impl PlayerLoop {
    pub const EMPTY: Self = Self {
        slot: None,
        requested: false,
        playing: false,
        selector: 0,
        event: 0,
    };
}

impl Audio {
    pub fn repeat(&mut self, cx: &Mix<'_, impl Mixer>, actor: u32, event: u32) {
        let index = side(cx.r, actor);
        if index >= 2 {
            return;
        }
        let Some(sample) = self.pool.bank.lookup(event, true) else {
            return;
        };
        let mut vacancy = None;
        for (i, c) in self.channels[index].iter_mut().enumerate() {
            if c.remaining != 0 && c.sample == sample {
                if c.handle.is_none() || self.pool.resolve(c.handle).is_some() {
                    c.refresh();
                    return;
                }
                c.remaining = 0;
            }
            if c.remaining == 0 && vacancy.is_none() {
                vacancy = Some(i);
            }
        }
        let Some(i) = vacancy else {
            return;
        };
        let source = Emitter::new(origin(cx.r, actor), actor);
        let voice = if self.running {
            self.start(cx, sample, source, Kind::Spatial, None)
        } else {
            None
        };
        // Only a nonzero opposite-view X keeps a failed request eligible
        // for retry. The prefix is still an independent sound.
        if voice.is_none() && source.point[0] == 0 {
            return;
        }
        let c = &mut self.channels[index][i];
        c.sample = sample;
        c.handle = voice.map(|s| self.pool.hold(s));
        c.refresh();
        self.prefix(cx, sample, source);
    }
    fn tick_channel(&mut self, cx: &Mix<'_, impl Mixer>, index: usize, i: usize, elapsed: u32) {
        let c = &mut self.channels[index][i];
        if c.remaining == 0 {
            return;
        }
        let voice = self.pool.resolve(c.handle);
        if c.expired(elapsed) {
            if let Some(slot) = voice {
                self.pool.stop(cx.mixer, slot);
            }
            return;
        }
        if selected(cx.r) != Some(index ^ 1) {
            return;
        }
        let actor = player(cx.r, index);
        let point = position(cx.r, actor);
        let sample = c.sample;
        let next = if let Some(slot) = voice {
            if let Some(levels) = self.listeners.prepare(cx.r, point, 0) {
                let levels = self.listeners.pan(cx.r, levels);
                self.pool.levels(cx.mixer, slot, levels);
                return;
            }
            self.pool.stop(cx.mixer, slot);
            None
        } else {
            self.start(cx, sample, Emitter::new(point, actor), Kind::Spatial, None)
        };
        let c = &mut self.channels[index][i];
        c.handle = next.map(|slot| self.pool.hold(slot));
        if next.is_none() {
            c.remaining = 0;
        }
    }
    pub(super) fn tick_channels(&mut self, cx: &Mix<'_, impl Mixer>, elapsed: u32) {
        for index in 0..2 {
            for i in 0..3 {
                self.tick_channel(cx, index, i, elapsed);
            }
        }
    }

    fn begin_loop(
        &mut self,
        cx: &Mix<'_, impl Mixer>,
        index: usize,
        event: u32,
        point: Point,
        actor: u32,
    ) {
        let slot = self.loops[index].slot;
        let source = Emitter::new(point, actor);
        let mut playing = false;
        if let Some(sample) = self.pool.bank.lookup(event, true)
            && self
                .start(cx, sample, source, Kind::Spatial, slot)
                .is_some()
        {
            self.prefix(cx, sample, source);
            playing = true;
        }
        // Latch the event even when inaudible in this view.
        let track = &mut self.loops[index];
        track.event = event;
        track.requested = true;
        track.playing = playing;
    }
    fn step(&mut self, cx: &Mix<'_, impl Mixer>, event: u32, actor: u32) {
        if let Some(slot) = self.play_event(cx, event, actor) {
            self.pool.strip_bonus(slot);
        }
    }
    fn stop_loop(&mut self, mixer: &impl Mixer, index: usize) {
        let track = &mut self.loops[index];
        if let Some(slot) = track.slot {
            self.pool.stop_sample(mixer, slot);
        }
        track.requested = false;
    }
    pub fn sound_loop(&mut self, cx: &Mix<'_, impl Mixer>, command: u32, actor: u32) {
        if command & 0x20 == 0 {
            return;
        }
        let index = side(cx.r, actor);
        if index >= 2 {
            return;
        }
        let track = self.loops[index];
        let selector = command & 7;
        if track.requested {
            if track.selector == selector {
                self.step(cx, selector + 56, actor);
                return;
            }
            self.play_event(cx, track.selector.wrapping_add(50), actor);
            self.stop_loop(cx.mixer, index);
        }
        if selector == 7 {
            return;
        }
        self.loops[index].selector = selector;
        if selector == 6 {
            self.step(cx, 61, actor);
        } else {
            self.begin_loop(cx, index, selector + 34, origin(cx.r, actor), actor);
        }
    }
    pub fn follow(&mut self, cx: &Mix<'_, impl Mixer>, event: u32, actor: u32) {
        let index = side(cx.r, actor);
        if index >= 2 || event == self.loops[index].selector {
            return;
        }
        if self.loops[index].requested {
            self.stop_loop(cx.mixer, index);
        }
        self.loops[index].selector = event;
        if event != 255 {
            self.begin_loop(cx, index, event, origin(cx.r, actor), actor);
        }
    }
    // Unlike the legacy one-listener path, keep every split-screen voice
    // running when the other pilot leaves this listener's range.
    fn mix_peer(&mut self, cx: &Mix<'_, impl Mixer>, view: usize) {
        let index = view ^ 1;
        let levels = self.listeners.at_actor(cx.r, view, player(cx.r, index));
        for channel in self.channels[index] {
            if channel.remaining != 0
                && let Some(slot) = self.pool.resolve(channel.handle)
            {
                self.pool.levels(cx.mixer, slot, levels);
            }
        }
        let track = self.loops[index];
        if track.requested
            && track.playing
            && let Some(slot) = track.slot
        {
            self.pool.levels(cx.mixer, slot, levels);
        }
    }
    pub(super) fn tick_loop(&mut self, cx: &Mix<'_, impl Mixer>) {
        let Some(view) = selected(cx.r) else {
            if let Some(local) = cx.r.focused() {
                self.mix_peer(cx, local as usize);
            }
            return;
        };
        let index = view ^ 1;
        let track = self.loops[index];
        if !track.requested {
            return;
        }
        let actor = player(cx.r, index);
        let point = position(cx.r, actor);
        if let Some(levels) = self.listeners.prepare(cx.r, point, 0) {
            if track.playing {
                let levels = self.listeners.pan(cx.r, levels);
                if let Some(slot) = track.slot {
                    self.pool.levels(cx.mixer, slot, levels);
                }
            } else {
                self.begin_loop(cx, index, track.event, point, actor);
            }
        } else {
            if track.playing
                && let Some(slot) = track.slot
            {
                self.pool.stop_sample(cx.mixer, slot);
            }
            self.loops[index].playing = false;
        }
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    use crate::audio::elapsed;
    #[test]
    fn channels_spend_one_pass_before_elapsed_time() {
        assert_eq!(elapsed(5, u32::MAX - 2), 8);
        assert_eq!(elapsed(5, 6), 0);
        for n in [300, 301, i32::MAX as u32] {
            assert_eq!(elapsed(n, 0), 300);
        }
        assert_eq!(elapsed(0x80000000, 0), 0);
        let mut channel = Channel::EMPTY;
        channel.refresh();
        assert!(!channel.expired(300));
        assert_eq!(channel.remaining, 30);
        assert!(!channel.expired(29));
        assert!(channel.expired(1));
        assert!(!channel.expired(1));
    }
}
