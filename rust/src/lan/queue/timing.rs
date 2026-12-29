//! Passive measurements for one visit. All times are wall microseconds.
//! Match a hitch by confirmed turn. Command numbers and local clocks can
//! differ. Keep the largest gaps and recent slow stretches until close.
use super::{MAX_PACKET, Queue};

#[derive(Default)]
struct Measure {
    count: u64,
    sum: u64,
    max: u64,
}

impl Measure {
    fn add(&mut self, value: u64) {
        self.count += 1;
        self.sum += value;
        self.max = self.max.max(value);
    }

    fn mean(&self) -> u64 {
        self.sum.checked_div(self.count).unwrap_or_default()
    }
}

struct Probe {
    through: u32,
    sent: u64,
    repeated: bool,
}

#[derive(Default, Clone, Copy)]
struct Frame {
    sample: u32,
    phase: u32,
    pre: u64,
    wait: u64,
    sync: u64,
    rechecks: u32,
    poll_gap_ms: u64,
    rx_burst: u32,
    work: u64,
    gap: u64,
    retransmits: u32,
    retries: u32,
    ack_max: u64,
    rtt_max: u64,
}

#[derive(Default, Clone, Copy)]
struct Delay {
    first: u32,
    last: u32,
    frames: u32,
    over50: u32,
    peak: Frame,
}

/// A burst of long waits can fill every worst-frame slot. Keep recent
/// shorter dips separately, with the turn and cost breakdown of the peak.
#[derive(Default)]
struct Recent {
    delays: [Delay; 16],
    interrupted: bool,
}

impl Recent {
    fn observe(&mut self, frame: Frame) {
        if frame.gap <= 33_000 {
            return;
        }
        // At 37.5 turns/s, split after about a second without a slow
        // frame. Also split continuous slowdown every eight seconds.
        let last = &self.delays[0];
        if last.frames == 0
            || self.interrupted
            || frame.sample.saturating_sub(last.last) > 38
            || frame.sample.saturating_sub(last.first) >= 300
        {
            self.interrupted = false;
            self.delays.rotate_right(1);
            self.delays[0] = Delay {
                first: frame.sample,
                ..Delay::default()
            };
        }
        let delay = &mut self.delays[0];
        delay.last = frame.sample;
        delay.frames += 1;
        delay.over50 += u32::from(frame.gap > 50_000);
        if frame.gap > delay.peak.gap {
            delay.peak = frame;
        }
    }

    fn report(&self, visit: u32, host: u8) {
        for d in self.delays.iter().rev().filter(|d| d.frames != 0) {
            let f = d.peak;
            crate::log!(
                "lan delay visit={visit} host={host} first={} last={} frames={} over50={} peak={} gap_us={} pre_us={} wait_us={} sync_us={} work_us={} rechecks={} poll_gap_ms={} rx_burst={}",
                d.first,
                d.last,
                d.frames,
                d.over50,
                f.sample,
                f.gap,
                f.pre,
                f.wait,
                f.sync,
                f.work,
                f.rechecks,
                f.poll_gap_ms,
                f.rx_burst
            );
        }
    }
}

#[derive(Default)]
pub(crate) struct Timing {
    through: u32,
    probe: Option<Probe>,
    payloads: u64,
    retransmits: u64,
    retries: u64,
    ack: Measure,
    rtt: Measure,
    last_rtt: Option<u64>,
    jitter: Measure,
    previous_end: Option<u64>,
    current: Option<(u64, Frame)>,
    inputs_ready: bool,
    waits: u64,
    wait: Measure,
    work: Measure,
    gaps: Measure,
    over50: u64,
    hitches: [Frame; 8],
    recent: Recent,
}

impl Timing {
    /// Called only on success, before mark_sent clears the reason to send.
    /// A packet can repeat older items alongside new ones. Count it once,
    /// distinguishing timer retries from repeats sent with an update or ACK.
    pub fn sent(&mut self, queue: &Queue, packet: &[u8; MAX_PACKET], now: u64) {
        let count = u32::from(packet[6]);
        if count == 0 {
            return;
        }
        let end = queue.sent + count;
        let repeat = queue.sent < self.through;
        let fresh = end > self.through;
        self.through = self.through.max(end);
        let Some((_, frame)) = &mut self.current else {
            self.probe = None;
            return;
        };
        self.payloads += 1;
        if repeat {
            self.retransmits += 1;
            frame.retransmits += 1;
            if !queue.dirty {
                self.retries += 1;
                frame.retries += 1;
            }
        }
        // Every packet begins at the oldest unacknowledged item. A fresh
        // tail gives one unambiguous probe, even in a mixed packet.
        if fresh {
            self.probe = Some(Probe {
                through: end,
                sent: now,
                repeated: false,
            });
        } else if let Some(probe) = &mut self.probe {
            probe.repeated = true;
        }
    }

    /// The observed RTT includes both peers' polling delays. Take at most
    /// one reading per cumulative ACK. After retransmission we know the
    /// first-send-to-ACK delay but cannot identify which copy arrived.
    pub fn received(&mut self, queue: &Queue, now: u64) {
        if self.probe.as_ref().is_none_or(|p| queue.sent < p.through) {
            return;
        }
        let probe = self.probe.take().unwrap();
        let Some((_, frame)) = &mut self.current else {
            return;
        };
        let us = now.saturating_sub(probe.sent);
        frame.ack_max = frame.ack_max.max(us);
        self.ack.add(us);
        if !probe.repeated {
            frame.rtt_max = frame.rtt_max.max(us);
            self.rtt.add(us);
            if let Some(previous) = self.last_rtt.replace(us) {
                self.jitter.add(previous.abs_diff(us));
            }
        }
    }

    /// Keep the host's network observations during ordinary pacing. The
    /// following turn takes the counters but starts its work clock later.
    pub fn between_turns(&mut self) {
        if let Some(end) = self.previous_end {
            self.current.get_or_insert_with(|| (end, Frame::default()));
        }
    }

    /// Host pacing happens before this boundary. On the guest the wait
    /// for the host's clock is part of the input exchange.
    pub fn begin(&mut self, sample: u32, phase: u32, now: u64) {
        self.inputs_ready = false;
        let (start, frame) = self.current.get_or_insert_with(Default::default);
        *start = now;
        frame.sample = sample;
        frame.phase = phase;
    }

    pub fn blocked(&mut self, us: u64) {
        if let Some((_, frame)) = &mut self.current {
            if self.inputs_ready {
                frame.sync += us;
            } else {
                frame.wait += us;
            }
        }
    }

    /// Only consecutive attempts inside one wait count. Normal pacing,
    /// drawing and the time between separate waits must stay out of it.
    pub fn recheck(&mut self, gap_ms: u64) {
        if let Some((_, frame)) = &mut self.current {
            frame.rechecks += 1;
            frame.poll_gap_ms = frame.poll_gap_ms.max(gap_ms);
        }
    }

    /// Include duplicates. Delayed copies can all become readable at once.
    pub fn drained(&mut self, packets: u32) {
        if let Some((_, frame)) = &mut self.current {
            frame.rx_burst = frame.rx_burst.max(packets);
        }
    }

    pub fn inputs_ready(&mut self) {
        self.inputs_ready = true;
    }

    pub fn interrupt(&mut self) {
        self.recent.interrupted = true;
        self.current = None;
        self.previous_end = None;
        self.probe = None;
        self.last_rtt = None;
    }

    pub fn finish(&mut self, now: u64) {
        let Some((start, mut frame)) = self.current.take() else {
            return;
        };
        // Include only complete pairs. Opening textures and time spent
        // at the pause panel must not become the worst gameplay hitch.
        let Some(previous) = self.previous_end.replace(now) else {
            // The guest may first poll for its action ACK after the draw.
            self.probe = None;
            return;
        };
        frame.gap = now.saturating_sub(previous);
        frame.pre = start.saturating_sub(previous);
        frame.work = now
            .saturating_sub(start)
            .saturating_sub(frame.wait + frame.sync);
        self.waits += u64::from(frame.wait != 0);
        self.wait.add(frame.wait);
        self.work.add(frame.work);
        self.gaps.add(frame.gap);
        self.recent.observe(frame);
        if frame.gap > 50_000 {
            self.over50 += 1;
            for saved in &mut self.hitches {
                if frame.gap > saved.gap {
                    core::mem::swap(saved, &mut frame);
                }
            }
        }
    }

    pub fn report(&self, visit: u32, host: bool) {
        let host = u8::from(host);
        crate::log!(
            "lan timing visit={visit} host={host} intervals={} gap_max_us={} over50={} waits={} wait_mean_us={} wait_max_us={} work_mean_us={} work_max_us={} payloads={} retransmits={} retries={} ack_n={} ack_max_us={} rtt_n={} rtt_mean_us={} rtt_max_us={} jitter_us={}",
            self.gaps.count,
            self.gaps.max,
            self.over50,
            self.waits,
            self.wait.mean(),
            self.wait.max,
            self.work.mean(),
            self.work.max,
            self.payloads,
            self.retransmits,
            self.retries,
            self.ack.count,
            self.ack.max,
            self.rtt.count,
            self.rtt.mean(),
            self.rtt.max,
            self.jitter.mean()
        );
        for f in self.hitches.iter().take_while(|f| f.gap != 0) {
            crate::log!(
                "lan hitch visit={visit} host={host} sample={} phase={} gap_us={} pre_us={} wait_us={} sync_us={} work_us={} retransmits={} retries={} ack_max_us={} rtt_max_us={} rechecks={} poll_gap_ms={} rx_burst={}",
                f.sample,
                f.phase,
                f.gap,
                f.pre,
                f.wait,
                f.sync,
                f.work,
                f.retransmits,
                f.retries,
                f.ack_max,
                f.rtt_max,
                f.rechecks,
                f.poll_gap_ms,
                f.rx_burst
            );
        }
        self.recent.report(visit, host);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::lan::{Item, Kind};

    fn send(q: &mut Queue, t: &mut Timing, us: u64) -> Vec<u8> {
        let mut b = [0; MAX_PACKET];
        let n = q.packet(us / 1000, &mut b);
        assert!(n > 0);
        t.sent(q, &b, us);
        q.mark_sent(us / 1000);
        b[..n].to_vec()
    }

    fn action(q: &mut Queue, sample: u32) {
        q.push(Item::new(Kind::Actions, 1, sample, &[sample]).unwrap())
            .unwrap();
    }

    #[test]
    fn one_rtt_per_ack_and_no_rtt_for_a_timer_retry() {
        let mut a = Queue::new(1, 0).unwrap();
        let mut b = Queue::new(1, 1).unwrap();
        let mut t = Timing::default();
        for (i, delay) in [1200, 3600, 2100, 15_000].into_iter().enumerate() {
            let at = i as u64 * 30_000;
            let sample = i as u32 + 1;
            t.begin(sample, 4, at);
            action(&mut a, sample);
            let mut packet = send(&mut a, &mut t, at);
            if i == 3 {
                // Lose the first copy and respond to the idle retry.
                packet = send(&mut a, &mut t, at + 12_000);
            }
            b.receive(&packet).unwrap();
            let reply = send(&mut b, &mut Timing::default(), at + delay / 2);
            for _ in 0..2 {
                a.receive(&reply).unwrap();
                t.received(&a, at + delay);
            }
            t.finish(at + delay);
        }
        assert_eq!((t.payloads, t.retransmits, t.retries), (5, 1, 1));
        assert_eq!((t.ack.count, t.ack.max), (4, 15_000));
        assert_eq!((t.rtt.count, t.rtt.mean(), t.rtt.max), (3, 2300, 3600));
        assert_eq!((t.jitter.count, t.jitter.mean()), (2, 1950));
    }

    #[test]
    fn guest_can_observe_an_ack_next_frame_but_not_across_warmup_or_pause() {
        let mut a = Queue::new(1, 0).unwrap();
        let mut b = Queue::new(1, 1).unwrap();
        let mut t = Timing::default();
        let mut other = Timing::default();
        // Admission traffic is outside the measurement window.
        action(&mut a, 1);
        b.receive(&send(&mut a, &mut t, 0)).unwrap();
        a.receive(&send(&mut b, &mut other, 1000)).unwrap();
        t.received(&a, 2000);
        assert_eq!((t.payloads, t.ack.count), (0, 0));
        t.begin(1, 4, 3000);
        for (i, start) in [3000, 163_000, 170_000].into_iter().enumerate() {
            action(&mut a, i as u32 + 2);
            b.receive(&send(&mut a, &mut t, start)).unwrap();
            let reply = send(&mut b, &mut other, start + 1000);
            if i == 2 {
                t.interrupt();
            }
            let end = start + [160_000, 7000, 8_000_000][i];
            t.finish(end);
            t.begin(i as u32 + 2, 4, end);
            a.receive(&reply).unwrap();
            t.received(&a, end);
        }
        assert_eq!((t.ack.count, t.rtt.max), (1, 7000));
    }

    #[test]
    fn account_for_idle_retries_and_acks_without_charging_game_work() {
        let mut a = Queue::new(1, 0).unwrap();
        let mut b = Queue::new(1, 1).unwrap();
        let mut t = Timing::default();
        t.begin(1, 4, 0);
        t.finish(1_000);
        for i in 2..=3 {
            let at = 30_000 * (i as u64 - 1);
            t.begin(i, 4, at);
            action(&mut a, i);
            let mut packet = send(&mut a, &mut t, at);
            t.finish(at + 2_000);
            t.between_turns();
            if i == 3 {
                packet = send(&mut a, &mut t, at + 12_000);
            }
            b.receive(&packet).unwrap();
            t.between_turns();
            a.receive(&send(&mut b, &mut Timing::default(), at + 13_000))
                .unwrap();
            t.received(&a, at + 14_000);
        }
        t.begin(4, 4, 90_000);
        t.finish(92_000);
        assert_eq!((t.payloads, t.retransmits, t.retries), (3, 1, 1));
        assert_eq!((t.ack.count, t.rtt.count), (2, 1));
        assert_eq!(t.work.max, 2_000);
    }

    #[test]
    fn partial_ack_of_a_mixed_packet_cannot_time_its_fresh_tail() {
        let mut a = Queue::new(1, 0).unwrap();
        let mut b = Queue::new(1, 1).unwrap();
        let mut t = Timing::default();
        let mut other = Timing::default();
        t.begin(1, 4, 0);
        action(&mut a, 1);
        b.receive(&send(&mut a, &mut t, 0)).unwrap();
        let first = send(&mut b, &mut other, 1000);
        action(&mut a, 2);
        b.receive(&send(&mut a, &mut t, 2000)).unwrap();
        a.receive(&first).unwrap();
        t.received(&a, 3000);
        assert_eq!((t.ack.count, t.rtt.count), (0, 0));
        a.receive(&send(&mut b, &mut other, 4000)).unwrap();
        t.received(&a, 5400);
        assert_eq!((t.rtt.count, t.rtt.max), (1, 3400));
        assert_eq!((t.payloads, t.retransmits, t.retries), (2, 1, 0));
    }

    #[test]
    fn correlate_wait_work_and_pacing_without_admission_or_pause() {
        let mut t = Timing::default();
        t.blocked(123_456);
        t.begin(1, 4, 0);
        t.finish(200_000);
        t.begin(2, 4, 222_000);
        t.blocked(1000);
        t.blocked(121_000);
        t.inputs_ready();
        t.blocked(500);
        t.finish(347_000);
        t.begin(3, 4, 347_000);
        t.blocked(2000);
        t.finish(465_000);
        t.begin(4, 4, 465_000);
        t.interrupt();
        t.finish(10_000_000);
        t.begin(5, 4, 11_000_000);
        t.finish(11_005_000);
        assert_eq!((t.gaps.count, t.over50, t.waits), (2, 2, 2));
        let f = t.hitches[0];
        assert_eq!((f.sample, f.gap, f.pre), (2, 147_000, 22_000));
        assert_eq!((f.wait, f.sync, f.work), (122_000, 500, 2500));
        assert_eq!((t.hitches[1].work, t.work.max), (116_000, 116_000));
        t.report(1, true);
    }

    #[test]
    fn distinguish_a_stalled_wait_loop_from_regular_polls_and_a_burst() {
        let mut t = Timing::default();
        t.begin(1, 4, 0);
        t.finish(26_667);
        t.begin(2, 4, 27_000);
        for _ in 0..120 {
            t.recheck(1);
        }
        t.drained(10);
        t.drained(1);
        t.blocked(120_000);
        t.finish(150_000);
        t.recheck(500);
        t.drained(16);
        t.begin(3, 4, 150_000);
        t.recheck(119);
        t.recheck(1);
        t.drained(1);
        t.blocked(120_000);
        t.finish(273_000);
        let [a, b, ..] = t.hitches;
        assert_eq!((a.wait, b.wait), (120_000, 120_000));
        assert_eq!((a.rechecks, a.poll_gap_ms, a.rx_burst), (120, 1, 10));
        assert_eq!((b.rechecks, b.poll_gap_ms, b.rx_burst), (2, 119, 1));
    }

    #[test]
    fn a_big_burst_cannot_hide_a_later_dip_below_fifty_ms() {
        let mut t = Timing::default();
        let mut now = 0;
        for sample in 1..=104 {
            t.begin(sample, 4, now);
            now += match sample {
                2..=11 => {
                    t.blocked(120_000);
                    135_000
                }
                100..=102 => 37_000,
                103 => 33_000,
                104 => 49_000,
                _ => 26_667,
            };
            t.finish(now);
        }
        assert!(t.hitches.iter().all(|f| f.wait == 120_000));
        let [new, old, ..] = t.recent.delays;
        assert_eq!(
            (old.first, old.last, old.frames, old.over50),
            (2, 11, 10, 10)
        );
        assert_eq!(
            (new.first, new.last, new.frames, new.over50),
            (100, 104, 4, 0)
        );
        assert_eq!((new.peak.sample, new.peak.work), (104, 49_000));
        t.interrupt();
        for sample in 105..=106 {
            t.begin(sample, 4, now);
            now += 60_000;
            t.finish(now);
        }
        assert_eq!(t.recent.delays[0].first, 106);
        assert_eq!(t.recent.delays[1].last, 104);
    }

    #[test]
    fn continuous_slowdown_keeps_only_recent_eight_second_windows() {
        let mut recent = Recent::default();
        for sample in 1..=5_000 {
            recent.observe(Frame {
                sample,
                gap: 50_000,
                ..Frame::default()
            });
        }
        let newest = recent.delays.first().unwrap();
        let oldest = recent.delays.last().unwrap();
        assert_eq!(
            (newest.first, newest.last, newest.over50),
            (4_801, 5_000, 0)
        );
        assert_eq!((oldest.first, oldest.last), (301, 600));
    }

    #[test]
    fn keep_only_eight_largest_gaps_strictly_over_50_ms() {
        let mut t = Timing::default();
        let mut now = 0;
        for i in 1..=12 {
            t.begin(i, 4, now);
            now += 49_998 + u64::from(i);
            t.finish(now);
        }
        assert_eq!((t.gaps.count, t.over50), (11, 10));
        assert_eq!(t.hitches.map(|f| f.sample), [12, 11, 10, 9, 8, 7, 6, 5]);
    }
}
