//! A map can submit frames without stepping the world. Match each accepted
//! world update to at most one frame on its own sample. Keep the two
//! denominators separate so a long look at the map cannot skew update time.
#![forbid(unsafe_code)]
use super::output::Stages;

#[derive(Default)]
pub struct Intervals {
    update_sample: Option<u32>,
    pub last: u32,
    pub submitted: u32,
    pub slowest: u32,
    pub update_draw_us: u32,
    count: u32,
    elapsed: u64,
    over33: u32,
    over50: u32,
    over100: u32,
    slow_update: u32,
    slow_tape: u32,
    update_count: u32,
    total_update: u64,
    total_draw: u64,
}

impl Intervals {
    pub fn step(&mut self, sample: u32) {
        self.update_sample = Some(sample);
    }

    pub fn updated(&self, sample: u32) -> bool {
        self.update_sample == Some(sample)
    }

    pub fn pause(&mut self) {
        self.last = 0;
    }

    pub fn submit(
        &mut self,
        sample: u32,
        turn: u32,
        tape: u32,
        times: Stages,
        submitted: u32,
        playing: bool,
    ) {
        let stepped = self.update_sample.take() == Some(sample);
        self.update_draw_us = if stepped {
            times.draw.wrapping_sub(times.update)
        } else {
            0
        };
        if playing && self.last != 0 {
            let gap = submitted.wrapping_sub(self.last);
            if gap > self.slowest {
                self.slowest = gap;
                self.slow_update = turn;
                self.slow_tape = tape;
            }
            self.count += 1;
            self.elapsed += u64::from(gap);
            self.total_draw += u64::from(submitted.wrapping_sub(times.draw));
            self.over33 += u32::from(gap > 33000);
            self.over50 += u32::from(gap > 50000);
            self.over100 += u32::from(gap > 100000);
            if stepped {
                self.update_count += 1;
                self.total_update += u64::from(self.update_draw_us);
            }
        }
        self.last = if playing { submitted } else { 0 };
        self.submitted += 1;
    }

    fn mean_update(&self) -> u64 {
        self.total_update
            .checked_div(self.update_count.into())
            .unwrap_or_default()
    }

    pub fn report(&self, id: u32) {
        let mean = self
            .elapsed
            .checked_div(self.count.into())
            .unwrap_or_default();
        crate::log!(
            "visit-timing id={id} intervals={} mean_us={mean} over33={} over50={} over100={} worst_update={} worst_tape={}",
            self.count,
            self.over33,
            self.over50,
            self.over100,
            self.slow_update,
            self.slow_tape
        );
        if self.count != 0 {
            crate::log!(
                "visit-stages id={id} intervals={} mean_update_draw_us={} mean_draw_submit_us={} update_intervals={}",
                self.count,
                self.mean_update(),
                self.total_draw / u64::from(self.count),
                self.update_count
            );
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn frame(v: &mut Intervals, sample: u32, us: u32, update: u32, draw: u32) {
        let times = Stages {
            update,
            draw,
            ..Default::default()
        };
        v.submit(sample, sample, 9, times, us, true);
    }
    #[test]
    fn tactical_draws_count_gaps_but_never_consume_old_steps() {
        let mut v = Intervals::default();
        v.step(1);
        assert!(v.updated(1));
        frame(&mut v, 1, 10000, 7900, 8000);
        assert_eq!((v.count, v.update_draw_us), (0, 100));
        frame(&mut v, 2, 37000, 7900, 36000);
        frame(&mut v, 3, 97000, 7900, 95000);
        assert_eq!((v.count, v.elapsed, v.total_draw), (2, 87000, 3000));
        assert_eq!((v.slowest, v.slow_update, v.slow_tape), (60000, 3, 9));
        assert_eq!((v.over33, v.over50, v.over100), (1, 1, 0));
        assert_eq!((v.update_count, v.mean_update()), (0, 0));
        v.step(4);
        frame(&mut v, 5, 124000, 99000, 122000);
        assert_eq!((v.update_draw_us, v.update_count), (0, 0));
        v.step(6);
        frame(&mut v, 6, 151000, 148000, 148000);
        assert_eq!((v.update_draw_us, v.update_count), (0, 1));
        v.step(7);
        frame(&mut v, 7, 268000, 152000, 262000);
        assert_eq!((v.update_draw_us, v.over100), (110000, 1));
        frame(&mut v, 7, 295000, 152000, 292000);
        assert_eq!((v.update_draw_us, v.update_count), (0, 2));
        assert_eq!((v.count, v.mean_update(), v.submitted), (6, 55000, 7));
        v.report(1);
    }
    #[test]
    fn pause_and_clock_wrap_break_different_pairs() {
        let mut v = Intervals::default();
        let top = u32::MAX;
        v.step(1);
        frame(&mut v, 1, top - 900, top - 1500, top - 1200);
        v.step(2);
        frame(&mut v, 2, 40, top - 60, 5);
        assert_eq!((v.count, v.elapsed, v.total_draw), (1, 941, 35));
        assert_eq!((v.update_draw_us, v.mean_update()), (66, 66));
        v.pause();
        v.step(3);
        frame(&mut v, 3, 6800040, 6798000, 6799000);
        assert_eq!((v.update_draw_us, v.count), (1000, 1));
        v.step(4);
        v.submit(
            4,
            4,
            0,
            Stages {
                update: 6824000,
                draw: 6825000,
                ..Default::default()
            },
            6827040,
            false,
        );
        frame(&mut v, 5, 13627040, 6824000, 13625000);
        assert_eq!((v.update_draw_us, v.count), (0, 1));
        v.step(6);
        frame(&mut v, 6, 13654040, 13652000, 13652100);
        assert_eq!((v.count, v.update_count, v.slowest), (2, 2, 27000));
        assert_eq!((v.mean_update(), v.over33), (83, 0));
    }
}
