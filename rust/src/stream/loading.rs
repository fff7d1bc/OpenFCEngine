//! During mission loading, scripts run between batches of completed reads.
//! Replay preserves these boundaries even if the worker has finished early.
//! Empty polls, physical reads and the disk worker remain independent.
#![forbid(unsafe_code)]
use super::reader::CAPACITY;
use crate::replay::Recording;

const RING: u32 = CAPACITY as u32;

#[derive(Debug, PartialEq, Eq)]
pub enum Error {
    Index,
    Unexpected,
    Stalled(u32),
    Mismatch,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum Purpose {
    Idle,
    Record,
    Playback,
    Legacy,
}

pub struct Loading {
    purpose: Purpose,
    batches: [u8; 2048],
    count: u32,
    pub index: u32,
    pub held: u32,
    since: u32,
}

impl Loading {
    pub const IDLE: Self = Self {
        purpose: Purpose::Idle,
        batches: [0; 2048],
        count: 0,
        index: 0,
        held: 0,
        since: 0,
    };
    pub fn begin(&mut self, recording: Option<&Recording>) {
        self.index = 0;
        self.held = 0;
        self.since = 0;
        self.count = 0;
        self.purpose = match recording {
            None => Purpose::Record,
            Some(record) if record.batch_count == 0 => Purpose::Legacy,
            Some(record) => {
                // Read only the validated prefix. Keep the stream independent
                // of reopening or replacing the viewer's file.
                self.count = record.batch_count;
                let n = self.count as usize;
                self.batches[..n].copy_from_slice(&record.batches[..n]);
                Purpose::Playback
            }
        };
    }
    pub fn finish(&mut self) -> (u32, u32) {
        self.purpose = Purpose::Idle;
        (self.index, self.held)
    }
    pub fn limit(&mut self, ready: u32, now: impl Fn() -> u32) -> Result<u32, Error> {
        if self.purpose != Purpose::Playback {
            return Ok(RING);
        }
        if ready > RING {
            return Err(Error::Index);
        }
        if ready == 0 {
            return Ok(0);
        }
        if self.index >= self.count {
            return Err(Error::Unexpected);
        }
        let want = u32::from(self.batches[self.index as usize]);
        if ready >= want {
            self.since = 0;
            return Ok(want);
        }
        // A partial prefix starts the timeout. The counter can wrap. A
        // completely empty head leaves an existing timer alone.
        if self.since == 0 {
            self.since = now()
        }
        if now().wrapping_sub(self.since) > 2000 {
            return Err(Error::Stalled(self.index));
        }
        self.held = self.held.wrapping_add(1);
        Ok(0)
    }
    /// True asks the writer to report an actual, non-empty batch.
    pub fn delivered(&mut self, blocks: u32) -> Result<bool, Error> {
        if blocks == 0 {
            return Ok(false);
        }
        match self.purpose {
            Purpose::Idle | Purpose::Legacy => return Ok(false),
            Purpose::Record => return Ok(true),
            Purpose::Playback => {}
        }
        if self.index >= self.count {
            return Err(Error::Mismatch);
        }
        let want = u32::from(self.batches[self.index as usize]);
        self.index += 1;
        if want == blocks {
            Ok(true)
        } else {
            Err(Error::Mismatch)
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn playback(batches: &[u8]) -> Loading {
        let mut r = Recording::empty();
        r.batch_count = batches.len() as u32;
        r.batches[..batches.len()].copy_from_slice(batches);
        let mut load = Loading::IDLE;
        load.begin(Some(&r));
        load
    }

    #[test]
    fn only_a_complete_prefix_can_leave_the_fifo() {
        let mut cases = 0;
        for head in 0..4 {
            for mask in 0..16 {
                let ready = (0..4)
                    .take_while(|i| mask & (1 << ((head + i) % 4)) != 0)
                    .count() as u32;
                for want in 1..=4 {
                    let mut l = playback(&[want as u8]);
                    let take = if ready >= want { want } else { 0 };
                    assert_eq!(l.limit(ready, || 100), Ok(take));
                    assert_eq!(l.index, 0);
                    let hold = ready != 0 && take == 0;
                    assert_eq!(l.held, u32::from(hold));
                    assert_eq!(l.since, if hold { 100 } else { 0 });
                    assert_eq!(l.delivered(take), Ok(take != 0));
                    assert_eq!(l.index, u32::from(take != 0));
                    cases += 1;
                }
            }
        }
        assert_eq!(cases, 256);
    }
    #[test]
    fn stalled_prefix_counts_milliseconds_across_clock_wrap() {
        let mut l = playback(&[2]);
        let start = u32::MAX - 900;
        assert_eq!(l.limit(1, || start), Ok(0));
        assert_eq!(l.limit(1, || start.wrapping_add(2000)), Ok(0));
        assert_eq!(
            l.limit(1, || start.wrapping_add(2001)),
            Err(Error::Stalled(0))
        );
        assert_eq!(l.held, 2);
        assert_eq!(l.limit(0, || unreachable!()), Ok(0));
        assert_eq!(l.since, start);
        assert_eq!(l.limit(3, || unreachable!()), Ok(2));
        assert_eq!(l.since, 0);
        assert_eq!(l.delivered(2), Ok(true));
        assert_eq!(l.limit(1, || 0), Err(Error::Unexpected));
        assert_eq!(l.delivered(1), Err(Error::Mismatch));
        assert_eq!(l.finish(), (1, 2));
    }
    #[test]
    fn invalid_inputs_and_zero_clock_preserve_the_first_offending_batch() {
        let mut l = playback(&[1, 2]);
        assert_eq!(l.limit(5, || 0), Err(Error::Index));
        assert_eq!(l.limit(u32::MAX, || 0), Err(Error::Index));
        assert_eq!(l.delivered(1), Ok(true));
        assert_eq!(l.limit(1, || 0), Ok(0));
        assert_eq!(l.limit(1, || 5), Ok(0));
        assert_eq!(l.limit(1, || 2006), Err(Error::Stalled(1)));
        assert_eq!(l.delivered(1), Err(Error::Mismatch));
        assert_eq!(l.finish(), (2, 2));
    }
    #[test]
    fn legacy_files_ignore_batches_and_a_new_recording_reports_them() {
        let mut l = playback(&[]);
        assert_eq!(l.limit(2, || unreachable!()), Ok(4));
        assert_eq!(l.delivered(3), Ok(false));
        l.begin(None);
        assert_eq!(l.limit(2, || unreachable!()), Ok(4));
        assert_eq!(l.delivered(0), Ok(false));
        assert_eq!(l.delivered(3), Ok(true));
        assert_eq!(l.finish(), (0, 0));
        assert_eq!(l.delivered(3), Ok(false));
    }
}
