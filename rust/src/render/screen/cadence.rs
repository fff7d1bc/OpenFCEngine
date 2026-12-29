//! Software presentation paces in whole refresh periods. An HD pass
//! that owns the swap bypasses this clock.
#[derive(Clone, Copy, Debug, Default)]
pub struct Clock {
    deadline: u64,
    pub previous_present: u64,
    mean_seconds: f64,
    pub intervals: i32,
    pub refresh: i32,
    stable: i32,
}

impl Clock {
    pub fn due(&mut self, now: u64, frequency: u64, refresh: i32, max_fps: i32) -> u64 {
        self.refresh = refresh;
        if self.previous_present == 0 || frequency == 0 {
            self.intervals = 1;
            self.deadline = now;
            return now;
        }
        // Exclude loading stalls. Include work measured after the last
        // actual present, independently of our target deadline.
        let seconds = now.wrapping_sub(self.previous_present) as f64 / frequency as f64;
        if seconds < 0.1 {
            self.mean_seconds = if self.mean_seconds > 0. {
                self.mean_seconds * 0.9 + seconds * 0.1
            } else {
                seconds
            };
        }
        let period = 1. / f64::from(refresh);
        let minimum = if max_fps > 0 {
            (f64::from(refresh) / f64::from(max_fps) + 0.25) as i32
        } else {
            1
        };
        let maximum = (refresh / 20).max(1);
        // Round up the predicted work, allowing 0.6 periods of slack.
        let need = self.mean_seconds / period - 0.6;
        let mut target = need as i32;
        target += i32::from(need > f64::from(target));
        target = target.max(minimum).clamp(1, maximum);
        // Increase the period count at once. Require a second of stable
        // headroom before shortening the frame.
        if target < self.intervals {
            self.stable += 1;
            if i64::from(self.stable) * i64::from(self.intervals) < i64::from(refresh) {
                target = self.intervals;
            } else {
                self.stable = 0
            }
        } else {
            self.stable = 0
        }
        self.intervals = target;
        let span = (f64::from(target) * period * frequency as f64) as u64;
        let due = self.deadline.wrapping_add(span);
        self.deadline = if due <= now || due - now >= frequency {
            now
        } else {
            due
        };
        self.deadline
    }
}

#[cfg(test)]
mod tests {
    use crate::render::screen::Clock;
    #[test]
    fn stalls_and_refresh_changes_preserve_one_second_of_headroom() {
        let mut clock = Clock::default();
        let hz = 1_000_000;
        let start = hz;
        assert_eq!(clock.due(start, hz, 60, 60), start);
        clock.previous_present = start;
        assert_eq!(clock.due(start + 2000, hz, 60, 60), start + 16666);
        let mut clock = Clock {
            previous_present: start,
            deadline: start,
            intervals: 1,
            ..Default::default()
        };
        assert_eq!(clock.due(start + 2000, hz, 120, 60), start + 16666);
        assert_eq!((clock.refresh, clock.intervals), (120, 2));
        let stalled = start + hz;
        assert_eq!(clock.due(stalled, hz, 120, 60), stalled);
        assert_eq!((clock.intervals, clock.mean_seconds), (2, 0.002));
        for n in 1..=30 {
            clock.previous_present = clock.deadline;
            let now = clock.previous_present + 2000;
            assert!(clock.due(now, hz, 60, 0) >= now);
            assert_eq!(clock.intervals, if n == 30 { 1 } else { 2 });
        }
    }
}
