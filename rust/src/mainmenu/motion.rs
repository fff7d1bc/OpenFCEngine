//! The game updates the rotating weapon icons at a much lower rate than
//! the pointer. While it moves, refresh independently without accumulating
//! a backlog of presentations. Only starting a paint consumes its deadline.
use super::{Menu, Records, active};

const MS: u64 = 1_000_000;
pub trait Display {
    fn visible(&self) -> bool;
    fn now(&self) -> u64;
    fn refresh(&self) -> f32;
}

pub struct Motion {
    pub until: u64,
    pub interval: u64,
    pub next: u64,
    start: u64,
    last: u64,
    longest: u64,
    frames: u32,
}

pub struct Sample {
    pub target: f64,
    pub rate: f64,
    pub longest: f64,
}

impl Motion {
    pub const fn new() -> Self {
        Self {
            until: 0,
            interval: 0,
            next: 0,
            start: 0,
            last: 0,
            longest: 0,
            frames: 0,
        }
    }
    pub(super) fn moved(&mut self, now: u64) {
        if now >= self.until {
            *self = Self::new();
        }
        self.until = now.wrapping_add(50 * MS);
    }
    pub fn started(&mut self, now: u64, reported: bool) -> Option<Sample> {
        if now >= self.until {
            *self = Self::new();
            return None;
        }
        if now < self.next || now - self.next > self.interval / 2 {
            self.next = now;
        }
        self.next = self.next.wrapping_add(self.interval);
        if reported {
            return None;
        }
        if self.frames == 0 {
            self.start = now;
        } else {
            self.longest = self.longest.max(now.wrapping_sub(self.last));
        }
        self.last = now;
        self.frames = self.frames.wrapping_add(1);
        let elapsed = now.wrapping_sub(self.start);
        (elapsed >= 750 * MS).then(|| Sample {
            target: 1e9 / self.interval as f64,
            rate: f64::from(self.frames - 1) * 1e9 / elapsed as f64,
            longest: self.longest as f64 / 1e6,
        })
    }
}

impl Menu {
    pub fn refresh_due(
        &mut self,
        r: Records<'_>,
        modal: bool,
        elapsed_ms: u32,
        window: &impl Display,
    ) -> bool {
        let highlight = self.focus != self.displayed && elapsed_ms >= 8;
        let motion = &mut self.motion;
        if (!highlight && motion.until == 0) || modal || self.replay_pending || !active(r) {
            return false;
        }
        if !window.visible() {
            *motion = Motion::new();
            return false;
        }
        if highlight {
            return true;
        }
        let now = window.now();
        if now >= motion.until {
            *motion = Motion::new();
            return false;
        }
        if motion.interval == 0 {
            let rate = window.refresh();
            let hz = if rate > 0.0 {
                rate.clamp(30., 240.)
            } else {
                60.
            };
            motion.interval = (1e9 / f64::from(hz)) as u64;
            let age = u64::from(elapsed_ms) * MS;
            motion.next = now.wrapping_add(motion.interval.saturating_sub(age));
        }
        now >= motion.next
    }
}
