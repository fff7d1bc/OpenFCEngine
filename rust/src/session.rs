//! One host submission can represent a world update, the tactical map,
//! or an idle repaint. Only a completed play frame may override the
//! regular display throttle. Timing a frame never advances the world.
#![forbid(unsafe_code)]
pub mod intervals;
pub mod output;
pub mod refresh;
pub mod schedule;
pub mod visits;

use intervals::Intervals;
use output::{Output, Stages, Submission};
use refresh::Refresh;

#[derive(Default)]
pub struct Frames {
    pub stages: Stages,
    pub refresh: Refresh,
    pub quick_menu: bool,
    pub ticks: u32,
    pub rendered: u32,
    pub pending: bool,
    pub visit: Visit,
    last_present: u32,
    previous_phase: u32,
    pending_update: u32,
    gate: Option<(u32, u32)>,
}

#[derive(Default)]
pub struct Visit {
    pub output: Output,
    pub timing: Intervals,
}

impl Frames {
    pub fn request(&mut self, eligible: bool) -> bool {
        self.refresh.requested = eligible;
        self.ticks = self.ticks.wrapping_add(1);
        self.ticks <= 4 || self.ticks.is_multiple_of(500)
    }

    pub fn priority(&self, unchanged: bool) -> (bool, bool) {
        (self.pending && self.refresh.due(unchanged), self.quick_menu)
    }

    pub fn sample(&mut self, us: u32) {
        self.stages.sample = us;
        self.refresh = Refresh::default();
    }

    pub fn step(&mut self, sample: u32, us: u32, first: bool) {
        self.stages.update = us;
        if first {
            self.last_present = 0;
            self.pending = false;
        }
        self.visit.timing.step(sample);
    }

    pub fn draw(&mut self, us: u32, update: u32, trace: Option<u32>) {
        self.rendered = self.rendered.wrapping_add(1);
        self.stages.draw = us;
        if let Some(id) = trace {
            if self.pending && self.pending_update != update && id != 0 {
                let (limit, age) = self.gate.unwrap_or_default();
                crate::log!(
                    "frame_pending visit={id} tick={update} previous={} gate_ms={limit} age_ms={age}",
                    self.pending_update
                );
            }
            self.pending_update = update;
            self.gate = None;
        }
        self.pending = true;
        self.refresh.requested = false;
    }

    pub fn deferred(&mut self, limit: u32, age: u32) {
        if self.pending {
            self.gate.get_or_insert((limit, age));
        }
    }

    pub fn submit(&mut self, us: u32, update: u32, phase: u32, trace: bool) {
        if trace
            || self.last_present == 0
            || phase != self.previous_phase
            || update.is_multiple_of(300)
        {
            let gap = if self.last_present == 0 {
                0
            } else {
                us.wrapping_sub(self.last_present)
            };
            let t = self.stages;
            crate::log!(
                "frame_us {update} {} {} {} {us} {gap} {phase}",
                t.sample,
                t.update,
                t.draw
            );
        }
        self.previous_phase = phase;
        self.last_present = us;
        self.pending = false;
    }

    pub fn measure(
        &mut self,
        playable: bool,
        world: Option<Submission>,
        previous: u32,
        focused: bool,
    ) {
        let contiguous = previous != 0 && (!playable || world.is_some());
        self.visit.output.start(world, contiguous, focused);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn only_a_world_picture_in_the_active_interval_can_pair() {
        let mut f = Frames::default();
        assert_eq!(f.priority(false), (false, false));
        f.quick_menu = true;
        assert_eq!(f.priority(false), (false, true));
        for n in 1..=501 {
            assert_eq!(f.request(n == 4), n <= 4 || n == 500);
            assert_eq!(f.refresh.requested, n == 4);
        }
        f.measure(true, Some(Submission::default()), 0, true);
        assert!(f.visit.output.pending().is_some());
        f.measure(true, None, 7, true);
        assert!(f.visit.output.pending().is_none());
    }
    #[test]
    fn pause_before_present_never_carries_the_first_camera_to_a_new_input() {
        let mut f = Frames::default();
        f.sample(1);
        f.step(1, 2, true);
        f.draw(3, 1, Some(1));
        f.refresh.unlock(true, 0);
        f.deferred(15, 1);
        f.deferred(250, 2);
        assert_eq!(f.gate, Some((15, 1)));
        f.sample(100);
        f.step(2, 101, false);
        f.draw(102, 2, Some(1));
        f.refresh.unlock(true, 1);
        f.refresh.requested = true;
        assert!(!f.refresh.due(false));
        f.submit(103, 2, 4, true);
        assert!(!f.pending);
        assert_eq!(f.rendered, 2);
        f.step(3, 120, true);
        assert_eq!(f.last_present, 0);
    }
}
