//! The host has one nominal update in which to receive a command, run
//! the simulation and render. Align the next interval to a late arrival.
//! A missed command uses the ordinary budget. Local work counts either way.
const PERIOD: u64 = 26_667;

pub const SLACK: u64 = 3_000;

/// Eight units of a 300 Hz clock are exactly 80,000 thirds of a
/// microsecond. Rounding each period up costs a whole input interval
/// over a long visit. Retain the fraction across polls. Rebase after a
/// delayed poll so a stalled presenter never generates a burst of reads.
#[derive(Default)]
pub struct CaptureClock {
    due_thirds: Option<u64>,
    last_read: Option<u64>,
}

impl CaptureClock {
    pub fn due(&self, now: u64) -> bool {
        self.due_thirds.is_none_or(|at| now.saturating_mul(3) >= at)
    }

    /// A host normally samples just before the simulation step. When a
    /// required reply moves that step later, do not skip a whole read.
    /// Allow one millisecond for the ordinary host poll. The last part
    /// of each frame spins without polling, so do not wait for another
    /// full network allowance. Measure from the actual physical read.
    pub fn overdue(&self, now: u64) -> bool {
        self.last_read
            .is_some_and(|at| now.saturating_sub(at) >= PERIOD + 1_000)
    }

    pub fn advance(&mut self, now: u64) {
        self.last_read = Some(now);
        let current = now.saturating_mul(3);
        let earliest = current.saturating_sub(3 * SLACK);
        // A host can start the next turn early after merging a backlog
        // of held keys. Count from that read, never from a future deadline.
        let start = self.due_thirds.unwrap_or(earliest).clamp(earliest, current);
        self.due_thirds = Some(start.saturating_add(80_000));
    }
}

#[derive(Default)]
pub struct Pacing {
    removed: u64,
    frame: Option<u64>,
    blocked: u64,
}

impl Pacing {
    pub fn begin(&mut self, now: u64) {
        debug_assert!(self.frame.is_none());
        self.frame = Some(now);
    }

    pub fn blocked(&mut self, us: u64) {
        if self.frame.is_some() {
            self.blocked += us;
        } else {
            // Admission and pause handshakes own no playing time.
            self.removed += us;
        }
    }

    /// Do not shorten the following interval by time spent waiting for a
    /// real command or a required checkpoint. Without this adjustment a
    /// small speed difference compounds into a long queue of stale turns.
    pub fn admit_pair(&mut self) {
        self.removed += core::mem::take(&mut self.blocked);
    }

    pub fn offset(&self, now: u64) -> u64 {
        let over = self.frame.map_or(0, |at| now.saturating_sub(at + PERIOD));
        self.removed + over.min(self.blocked)
    }

    pub fn finish(&mut self, now: u64) {
        self.removed = self.offset(now);
        self.frame = None;
        self.blocked = 0;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn waiting_for_the_first_pair_keeps_a_full_interval_until_the_second() {
        let mut pacing = Pacing::default();
        pacing.begin(100_000);
        pacing.blocked(11_500);
        pacing.admit_pair();
        pacing.finish(114_000);
        assert_eq!(pacing.offset(114_000), 11_500);
        pacing.begin(111_500 + PERIOD);
        pacing.blocked(2_000);
        pacing.finish(111_500 + PERIOD + 5_000);
        assert_eq!(pacing.offset(200_000), 11_500);
    }

    #[test]
    fn late_arrivals_adjust_phase_but_empty_deadlines_do_not() {
        let mut p = Pacing::default();
        let mut now = 0;
        for i in 0..1_800 {
            p.begin(now);
            p.blocked(267);
            p.admit_pair();
            p.finish(now + 4_000);
            now += PERIOD + 267;
            assert_eq!(now - p.offset(now), PERIOD * (i + 1));
        }
        let before = p.offset(now);
        for _ in 0..6 {
            p.begin(now);
            p.blocked(SLACK);
            p.finish(now + SLACK + 4_000);
            now += PERIOD;
            assert_eq!(p.offset(now), before);
        }
    }

    #[test]
    fn a_late_reply_does_not_leave_a_gap_until_the_next_host_turn() {
        let mut clock = CaptureClock::default();
        let start = 1_000_000;
        assert!(!clock.overdue(start));
        clock.advance(start);
        assert!(!clock.overdue(start + PERIOD));
        assert!(!clock.overdue(start + PERIOD + 999));
        // A 9 ms phase shift puts the last sleeping poll at ~29 ms.
        // The next sample at the beginning of a turn is at 35.7 ms.
        assert!(clock.overdue(start + 29_000));
        // The reply landed 24 ms into the period. A key held from 5 to
        // 40 ms has already lifted by the next turn at 50.7 ms.
        let read = start + PERIOD + 1_000;
        assert!(clock.overdue(read));
        clock.advance(read);
        assert!(!clock.due(start + 24_000 + PERIOD));
        assert!(!clock.overdue(start + 24_000 + PERIOD));
    }

    #[test]
    fn a_full_hour_of_guest_samples_keeps_the_same_phase() {
        let mut clock = CaptureClock::default();
        let start = 6_000_000_000;
        assert!(clock.due(start));
        clock.advance(start);
        for n in 1..=135_000_u64 {
            let due = start - SLACK + (n * 80_000).div_ceil(3);
            assert!(!clock.due(due - 1));
            assert!(clock.due(due));
            clock.advance(due + n % 1_500);
        }
    }

    #[test]
    fn an_early_host_turn_cannot_postpone_the_next_keyboard_poll() {
        let mut clock = CaptureClock::default();
        clock.advance(1_000_000);
        clock.advance(1_024_000);
        assert!(!clock.due(1_030_000));
        clock.advance(1_030_000);
        assert!(!clock.due(1_056_666));
        assert!(clock.due(1_056_667));
    }

    #[test]
    fn a_stalled_poll_takes_a_single_new_read() {
        let mut clock = CaptureClock::default();
        clock.advance(80_000);
        assert!(clock.due(233_000));
        clock.advance(233_000);
        assert!(!clock.due(233_000 + PERIOD - SLACK - 1));
        assert!(clock.due(233_000 + PERIOD - SLACK));
    }
    #[test]
    fn short_response_and_render_fit_inside_one_update() {
        let mut p = Pacing::default();
        p.blocked(111);
        p.begin(1000);
        p.blocked(5700);
        p.finish(12000);
        assert_eq!(p.offset(27000), 111);
    }
    #[test]
    fn lost_command_does_not_accelerate_the_next_frame() {
        let mut p = Pacing::default();
        p.begin(7000);
        p.blocked(90000);
        assert_eq!(p.offset(97000), 90000 - PERIOD);
        // Rendering after receipt can still use the same frame's budget.
        p.finish(102000);
        assert_eq!(p.offset(105000), 95000 - PERIOD);
        p.begin(102000);
        p.blocked(3300);
        p.blocked(900);
        p.finish(155000);
        assert_eq!(p.offset(180000), 95000 - PERIOD + 4200);
    }
    #[test]
    fn excess_wait_cannot_hide_work_or_leak_into_a_menu() {
        let mut p = Pacing::default();
        p.begin(0);
        p.blocked(5000);
        p.finish(32000);
        assert_eq!(p.offset(80000), 5000);
        p.finish(84000);
        p.blocked(18000);
        assert_eq!(p.offset(98000), 23000);
    }
}
