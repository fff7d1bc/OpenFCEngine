//! A local command can wait behind a lost packet even when the host never
//! misses a frame. Measure from device sampling to observing the decision
//! on the same machine. Neither clock synchronization nor a tape is needed.
use super::{HISTORY, Line};

#[derive(Default)]
pub struct InputTiming {
    captured: [u64; HISTORY],
    depth: usize,
    confirmed: u64,
    total: u64,
    maximum: u64,
    worst: u32,
    over50: u64,
}

impl InputTiming {
    pub fn sampled(&mut self, local: &Line, now: u64) {
        // A new sample cannot reuse a slot until its old command has
        // been applied or retired at a boundary.
        self.captured[local.issued as usize % HISTORY] = now;
        self.depth = self.depth.max(local.pending.len());
    }

    pub fn accepted(&mut self, local: &Line, turn: u32, now: u64) {
        // Repeated levels can merge. Measure only the newest command used
        // on this turn. Continuing old movement supplies no new reading.
        if local.missing != 0 {
            return;
        }
        let age = now.saturating_sub(self.captured[local.through as usize % HISTORY]);
        self.confirmed += 1;
        self.total += age;
        if age > self.maximum {
            self.maximum = age;
            self.worst = turn;
        }
        self.over50 += u64::from(age > 50_000);
    }

    pub fn report(&self, visit: u32) {
        crate::log!(
            "lan inputs visit={visit} confirmed={} queued_max={} age_mean_us={} age_max_us={} age_at={} over50={}",
            self.confirmed,
            self.depth,
            self.total.checked_div(self.confirmed).unwrap_or_default(),
            self.maximum,
            self.worst,
            self.over50
        );
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn measure_only_the_newest_command_used_by_a_real_turn() {
        let mut line = Line::default();
        let mut ages = InputTiming::default();
        // A cancelled load can finish before either player takes a turn.
        ages.report(1);
        for i in 1..=HISTORY {
            line.push(0).unwrap();
            ages.sampled(&line, 100 * i as u64);
        }
        line.decide(0, [0; 3], true).unwrap();
        ages.accepted(&line, 1, 200);
        line.decide(0, [0; 3], true).unwrap();
        ages.accepted(&line, 2, 52_000);
        line.decide(0, [0; 3], true).unwrap();
        ages.accepted(&line, 3, 80_000);
        line.push(0).unwrap();
        ages.sampled(&line, 90_000);
        line.discard().unwrap();
        line.push(0).unwrap();
        ages.sampled(&line, 300_000);
        line.take_local().unwrap();
        ages.accepted(&line, 4, 300_050);
        let peak = 52_000 - 100 * HISTORY as u64;
        ages.report(2);
        assert_eq!((ages.depth, ages.confirmed, ages.over50), (HISTORY, 3, 1));
        assert_eq!(
            (ages.maximum, ages.worst, ages.total),
            (peak, 2, peak + 150)
        );
    }
}
