//! Optional lobby echoes stay outside the ordered game and vote queues.
//! Only the sender reads its clock. A peer with a slow menu poll returns
//! a busy reply so the sender discards the sample without counting a loss.

pub type Packet = [u8; 20];
const INTERVAL_MS: u64 = 250;
const TIMEOUT_MS: u64 = 500;
const POLL_GAP_MS: u64 = 20;
const FRESH_MS: u64 = 2_000;
const WINDOW: usize = 5;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Reading {
    pub ms: u32,
    pub unstable: bool,
}

impl Reading {
    pub fn warning(self) -> bool {
        self.unstable || self.ms > 80
    }

    pub fn label(self) -> &'static [u8] {
        match self.ms {
            _ if self.unstable => b"UNSTABLE",
            _ if self.warning() => b"HIGH LATENCY",
            0..=30 => b"GREAT",
            31..=59 => b"GOOD",
            _ => b"FAIR",
        }
    }
}

#[derive(Clone, Copy)]
struct Sample {
    at: u64,
    ms: Option<u32>,
}

#[derive(Default)]
pub struct Quality {
    token: u64,
    polled: Option<u64>,
    next: u64,
    pending: Option<u64>,
    recent: [Option<Sample>; WINDOW],
}

impl Quality {
    fn select(&mut self, token: u64) {
        if self.token != token {
            *self = Self {
                token,
                ..Self::default()
            };
        }
    }

    fn stalled(&self, now: u64) -> bool {
        self.polled
            .is_some_and(|last| now.saturating_sub(last) > POLL_GAP_MS)
    }

    fn record(&mut self, at: u64, ms: Option<u32>) {
        self.recent.rotate_right(1);
        self.recent[0] = Some(Sample { at, ms });
    }

    /// Called once per socket poll after draining the confirmed peer.
    /// Allow one outstanding query. A delayed poll never sends a burst.
    pub fn tick(&mut self, now: u64, token: u64) -> Option<Packet> {
        self.select(token);
        let stalled = self.stalled(now);
        self.polled = Some(now);
        if let Some(sent) = self.pending
            && now.saturating_sub(sent) >= TIMEOUT_MS
        {
            self.pending = None;
            if !stalled {
                self.record(now, None);
            }
        }
        if token == 0 || self.pending.is_some() || now < self.next {
            return None;
        }
        self.next = now.saturating_add(INTERVAL_MS);
        self.pending = Some(now);
        let mut query = [0; 20];
        query[..4].copy_from_slice(b"OFPQ");
        query[4..12].copy_from_slice(&token.to_le_bytes());
        query[12..].copy_from_slice(&now.to_le_bytes());
        Some(query)
    }

    /// The caller checks the peer address. Only queries elicit replies.
    pub fn receive(&mut self, now: u64, token: u64, bytes: &[u8]) -> Option<Packet> {
        self.select(token);
        let mut packet: Packet = bytes.try_into().ok()?;
        if token == 0 || packet[4..12] != token.to_le_bytes() {
            return None;
        }
        match &packet[..4] {
            b"OFPQ" => {
                packet[..4].copy_from_slice(if self.stalled(now) { b"OFPB" } else { b"OFPR" });
                return Some(packet);
            }
            b"OFPR" | b"OFPB" => {
                let sent = self.pending?;
                let age = now.checked_sub(sent)?;
                if packet[12..] == sent.to_le_bytes() && age < TIMEOUT_MS {
                    self.pending = None;
                    if &packet[..4] == b"OFPR" && !self.stalled(now) {
                        self.record(now, Some(age as u32));
                    }
                }
            }
            _ => {}
        }
        None
    }

    pub fn reading(&self) -> Option<Reading> {
        let now = self.polled?;
        let mut times = [0; WINDOW];
        let (mut n, mut missed) = (0, 0);
        for sample in self.recent.iter().flatten() {
            if now.saturating_sub(sample.at) > FRESH_MS {
                continue;
            }
            if let Some(ms) = sample.ms {
                times[n] = ms;
                n += 1;
            } else {
                missed += 1;
            }
        }
        // Three timeouts can push earlier good samples out of the window.
        // Keep the warning while a fresh reading remains. Never invent zero.
        if n == 0 || (n < 3 && missed < 3) {
            return None;
        }
        let times = &mut times[..n];
        times.sort_unstable();
        let ms = (times[(n - 1) / 2] + times[n / 2]) / 2;
        // A single late echo should not turn a steady link into a warning.
        let spikes = times.iter().filter(|&&t| t >= ms + 40).count();
        Some(Reading {
            ms,
            unstable: missed + spikes >= 2,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const TOKEN: u64 = 79;

    // Keep polling while idle. The UI need not redraw to get a new reading.
    fn until(q: &mut Quality, at: u64) {
        for t in q.polled.map_or(0, |t| t + 1)..at {
            assert!(q.tick(t, TOKEN).is_none());
        }
    }

    fn round_trip(q: &mut Quality, ms: u64) {
        let at = q.next;
        until(q, at);
        let query = q.tick(at, TOKEN).unwrap();
        let response = Quality::default().receive(12, TOKEN, &query).unwrap();
        until(q, at + ms);
        assert!(q.receive(at + ms, TOKEN, &response).is_none());
        assert!(q.tick(at + ms, TOKEN).is_none());
    }

    #[test]
    fn grade_after_three_and_prefer_instability_to_a_good_median() {
        for (ms, label) in [
            (0, "GREAT"),
            (30, "GREAT"),
            (31, "GOOD"),
            (59, "GOOD"),
            (60, "FAIR"),
            (80, "FAIR"),
            (81, "HIGH LATENCY"),
        ] {
            let mut q = Quality::default();
            round_trip(&mut q, ms);
            round_trip(&mut q, ms);
            assert_eq!(q.reading(), None);
            round_trip(&mut q, ms);
            assert_eq!(q.reading().unwrap().label(), label.as_bytes());
            assert_eq!(q.reading().unwrap().warning(), ms > 80);
        }
        let mut q = Quality::default();
        for ms in [8, 120, 10, 12] {
            round_trip(&mut q, ms);
        }
        assert_eq!(
            q.reading(),
            Some(Reading {
                ms: 11,
                unstable: false
            })
        );
        round_trip(&mut q, 105);
        assert_eq!(q.reading().unwrap().label(), b"UNSTABLE");
        assert!(q.reading().unwrap().warning());
        round_trip(&mut q, 12);
        round_trip(&mut q, 12);
        assert_eq!(q.reading().unwrap().label(), b"GREAT");
    }

    #[test]
    fn timeouts_retire_the_probe_and_only_recent_replies_count() {
        let mut q = Quality::default();
        for _ in 0..3 {
            round_trip(&mut q, 35);
        }
        until(&mut q, 750);
        let lost = q.tick(750, TOKEN).unwrap();
        let late = Quality::default().receive(0, TOKEN, &lost).unwrap();
        until(&mut q, 1250);
        assert!(q.receive(1250, TOKEN, &late).is_none());
        assert!(q.tick(1250, TOKEN).is_some());
        assert_eq!(q.reading().unwrap().label(), b"GOOD");
        assert!(q.receive(1251, TOKEN, &late).is_none());
        until(&mut q, 1750);
        assert!(q.tick(1750, TOKEN).is_some());
        assert!(q.reading().unwrap().unstable);
        until(&mut q, 2250);
        assert!(q.tick(2250, TOKEN).is_some());
        assert_eq!(q.reading().unwrap().label(), b"UNSTABLE");
        until(&mut q, 2750);
        assert!(q.tick(2750, TOKEN).is_some());
        assert_eq!(q.reading(), None);
    }

    #[test]
    fn a_slow_poll_on_either_end_is_inconclusive() {
        let mut q = Quality::default();
        for _ in 0..3 {
            round_trip(&mut q, 8);
        }
        for at in [750, 1000, 1250, 1500] {
            until(&mut q, at);
            let query = q.tick(at, TOKEN).unwrap();
            let mut peer = Quality::default();
            peer.tick(0, TOKEN);
            let remote = at <= 1000;
            let reply = peer
                .receive(if remote { 100 } else { 1 }, TOKEN, &query)
                .unwrap();
            if remote {
                until(&mut q, at + 100);
            }
            assert!(q.receive(at + 100, TOKEN, &reply).is_none());
            assert!(q.tick(at + 100, TOKEN).is_none());
            assert_eq!(
                q.reading(),
                Some(Reading {
                    ms: 8,
                    unstable: false
                })
            );
        }
        assert!(q.tick(4500, TOKEN).is_some());
        assert_eq!(q.reading(), None);
    }

    #[test]
    fn ignore_other_traffic_and_reset_on_rejoin() {
        let mut q = Quality::default();
        assert!(q.tick(0, 0).is_none());
        let packet = q.tick(0, TOKEN).unwrap();
        let mut peer = Quality::default();
        assert!(peer.receive(0, TOKEN + 1, &packet).is_none());
        assert!(peer.receive(0, TOKEN, &packet[..19]).is_none());
        let mut other = packet;
        other[..4].copy_from_slice(b"OFPL");
        assert!(peer.receive(0, TOKEN, &other).is_none());
        let reply = peer.receive(0, TOKEN, &packet).unwrap();
        let mut wrong = reply;
        wrong[12] ^= 1;
        assert!(q.receive(1, TOKEN, &wrong).is_none());
        assert!(q.receive(2, TOKEN, &reply).is_none());
        assert!(q.receive(3, TOKEN, &reply).is_none());
        assert_eq!(q.reading(), None);
        round_trip(&mut q, 5);
        assert_eq!(q.reading(), None);
        round_trip(&mut q, 6);
        assert_eq!(q.reading().unwrap().ms, 5);
        assert!(q.tick(510, TOKEN + 1).is_some());
        assert_eq!(q.reading(), None);
        assert!(q.receive(511, TOKEN + 1, &reply).is_none());
    }
}
