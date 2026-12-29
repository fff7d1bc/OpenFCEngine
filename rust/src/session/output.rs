//! Observe an actual return from the presenter. A late picture followed by
//! an early one is easily lost in an average. Keep the two neighboring
//! intervals and stage times of the longest gap, without allocating per frame.
//! The compositor may still have the returned image queued.
#![forbid(unsafe_code)]

#[derive(Default, Debug, Clone, Copy)]
pub struct Stages {
    pub sample: u32,
    pub update: u32,
    pub draw: u32,
    pub scene: u32,
    pub unlock: u32,
}

impl Stages {
    fn ordered(self, submitted: u32) -> bool {
        let since = |t: u32| t.wrapping_sub(self.sample);
        since(self.draw) <= since(self.scene)
            && since(self.scene) <= since(self.unlock)
            && since(self.unlock) <= since(submitted)
    }
}

#[derive(Default, Debug, Clone, Copy)]
pub struct Submission {
    pub update: u32,
    pub tape: u32,
    pub delta: u32,
    pub hd: bool,
    pub stages: Stages,
    pub hook: u32,
}

#[derive(Default, Debug, Clone, Copy)]
struct Picture {
    submitted: Submission,
    image: u32,
    begin: u32,
    end: u32,
}

#[derive(Default, Debug)]
struct Peak {
    duration: u32,
    update: u32,
}

impl Peak {
    fn observe(&mut self, duration: u32, update: u32) {
        if duration > self.duration {
            *self = Self { duration, update };
        }
    }
}

#[derive(Default, Debug)]
struct Longest {
    picture: Picture,
    before: u32,
    duration: u32,
    after: u32,
    input_gap: u32,
    hook_gap: u32,
}

#[derive(Default, Debug)]
pub struct Output {
    pending: Option<Submission>,
    last: Option<Picture>,
    previous_gap: u32,
    following: bool,
    intervals: u32,
    repeats: u32,
    missed: u32,
    unavailable: u32,
    under23: u32,
    over30: u32,
    over33: u32,
    over50: u32,
    shortest: u32,
    longest: Longest,
    work: Peak,
    output: Peak,
}

impl Output {
    /// A menu, a tactical map or a change of renderer breaks the current
    /// pair. The visit still owns its counts and worst completed interval.
    pub fn interrupt(&mut self) {
        self.pending = None;
        self.last = None;
        self.previous_gap = 0;
        self.following = false;
    }

    pub fn start(&mut self, frame: Option<Submission>, continuous: bool, focused: bool) {
        if !continuous {
            self.interrupt();
        }
        self.pending = frame;
        if let Some(frame) = frame
            && (!focused || !frame.stages.ordered(frame.hook))
        {
            self.interrupt();
        }
    }

    pub fn pending(&self) -> Option<Submission> {
        self.pending
    }

    pub fn presented(&mut self, image: u32, begin: u32, end: u32) {
        let Some(submitted) = self.pending.take() else {
            return;
        };
        if image == 0 {
            self.unavailable += 1;
            self.interrupt();
            return;
        }
        let current = Picture {
            submitted,
            image,
            begin,
            end,
        };
        if let Some(last) = self.last {
            if last.submitted.hd != submitted.hd {
                self.interrupt();
            } else if image == last.image {
                self.repeats += 1;
                return;
            } else {
                self.pair(last, current);
            }
        }
        self.last = Some(current);
    }

    fn pair(&mut self, last: Picture, current: Picture) {
        // Both elapsed times and frame identifiers are wrapping host counters.
        self.missed = self
            .missed
            .wrapping_add(current.image.wrapping_sub(last.image).wrapping_sub(1));
        let gap = current.end.wrapping_sub(last.end);
        if self.intervals == 0 || gap < self.shortest {
            self.shortest = gap;
        }
        self.intervals += 1;
        self.under23 += u32::from(gap < 23000);
        self.over30 += u32::from(gap > 30000);
        self.over33 += u32::from(gap > 33000);
        self.over50 += u32::from(gap > 50000);
        if self.following {
            self.longest.after = gap;
        }
        self.following = gap > self.longest.duration;
        let f = current.submitted;
        if self.following {
            self.longest = Longest {
                picture: current,
                before: self.previous_gap,
                duration: gap,
                after: 0,
                input_gap: f.stages.sample.wrapping_sub(last.submitted.stages.sample),
                hook_gap: f.hook.wrapping_sub(last.submitted.hook),
            };
        }
        self.previous_gap = gap;
        self.work
            .observe(f.stages.unlock.wrapping_sub(f.stages.sample), f.update);
        self.output
            .observe(current.end.wrapping_sub(f.hook), f.update);
    }

    pub fn report(&self, id: u32) {
        if self.intervals == 0 && self.unavailable == 0 && self.repeats == 0 {
            return;
        }
        let peak = &self.longest;
        crate::log!(
            "visit-output id={id} intervals={} min_us={} max_us={} under23={} over30={} over33={} over50={} repeated={} missed={} unavailable={} max_work_us={} work_update={} max_output_us={} output_update={}",
            self.intervals,
            self.shortest,
            peak.duration,
            self.under23,
            self.over30,
            self.over33,
            self.over50,
            self.repeats,
            self.missed,
            self.unavailable,
            self.work.duration,
            self.work.update,
            self.output.duration,
            self.output.update
        );
        if peak.duration == 0 {
            return;
        }
        let p = peak.picture;
        let f = p.submitted;
        let t = f.stages;
        crate::log!(
            "visit-output-peak id={id} update={} tape={} delta={} hd={} image={} before_us={} gap_us={} after_us={} sample_gap_us={} hook_gap_us={} build_us={} scene_us={} software_us={} unlock_hook_us={} hook_call_us={} call_us={}",
            f.update,
            f.tape,
            f.delta,
            u8::from(f.hd),
            p.image,
            peak.before,
            peak.duration,
            peak.after,
            peak.input_gap,
            peak.hook_gap,
            t.draw.wrapping_sub(t.sample),
            t.scene.wrapping_sub(t.draw),
            t.unlock.wrapping_sub(t.scene),
            f.hook.wrapping_sub(t.unlock),
            p.begin.wrapping_sub(f.hook),
            p.end.wrapping_sub(p.begin)
        );
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn present(o: &mut Output, image: u32, sample: u32, work: u32, output: u32, hd: bool) {
        let unlock = sample.wrapping_add(work);
        let hook = unlock.wrapping_add(500);
        let stages = Stages {
            sample,
            update: sample,
            draw: sample,
            scene: sample,
            unlock,
        };
        o.start(
            Some(Submission {
                update: image,
                stages,
                hook,
                hd,
                ..Submission::default()
            }),
            true,
            true,
        );
        assert!(o.pending().is_some());
        o.presented(image, hook.wrapping_add(100), hook.wrapping_add(output));
        assert!(o.pending().is_none());
    }
    #[test]
    fn late_picture_and_early_recovery_across_clock_wrap() {
        let mut o = Output::default();
        for (i, (work, output)) in [(4500, 1000), (4500, 1000), (6500, 9000), (4500, 1000)]
            .into_iter()
            .enumerate()
        {
            present(
                &mut o,
                i as u32 + 1,
                (u32::MAX - 39999).wrapping_add(i as u32 * 27000),
                work,
                output,
                false,
            );
            if i == 2 {
                assert_eq!(o.longest.after, 0);
            }
        }
        assert_eq!((o.intervals, o.shortest), (3, 17000));
        assert_eq!((o.under23, o.over30, o.over33, o.over50), (1, 1, 1, 0));
        let p = &o.longest;
        assert_eq!((p.before, p.duration, p.after), (27000, 37000, 17000));
        assert_eq!((p.input_gap, p.hook_gap), (27000, 29000));
        assert_eq!(
            (p.picture.submitted.update, p.picture.image, p.picture.end),
            (3, 3, 30000)
        );
        assert_eq!(
            (
                o.work.duration,
                o.work.update,
                o.output.duration,
                o.output.update
            ),
            (6500, 3, 9000, 3)
        );
        o.report(1);
    }
    #[test]
    fn repaints_never_consume_another_interval() {
        let mut o = Output::default();
        for (image, t) in [(10, 0), (10, 27000), (12, 54000), (0, 81000), (13, 108000)] {
            present(&mut o, image, t, 4500, 1000, true);
        }
        present(&mut o, 14, 135000, 4500, 1000, false);
        assert_eq!(
            (o.intervals, o.repeats, o.missed, o.unavailable),
            (1, 1, 1, 1)
        );
        assert_eq!(
            (o.longest.duration, o.longest.before, o.longest.after),
            (54000, 0, 0)
        );
        o.interrupt();
        o.presented(0, 0, 0);
        assert_eq!(o.unavailable, 1);
    }
    #[test]
    fn filter_lost_focus_and_unordered_work() {
        let mut o = Output::default();
        let mut s = Submission::default();
        s.stages.draw = 8;
        s.stages.scene = 7;
        s.stages.unlock = 10;
        s.hook = 12;
        o.start(Some(s), true, true);
        assert!(o.pending().is_none());
        s.stages.scene = 9;
        o.start(Some(s), true, false);
        assert!(o.pending().is_none());
        o.start(Some(s), false, true);
        assert!(o.pending().is_some());
    }
}
