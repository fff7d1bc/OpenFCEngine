//! Recording has two boundaries within a simulation update. Restore the
//! clocks before keyboard binding, then publish the two players' actions
//! together. The tactical map has its own clock between those boundaries.
use crate::replay::v1::Input;

#[repr(C)]
#[derive(Default)]
pub struct Inputs {
    pub tick: u32,
    pub publishing: u32,
    pub pending: u32,
    pub timed: u32,
    seeds: [u32; 8],
    used: u32,
}

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Seed {
    Live(u32),
    Echo(u32),
    Buffered(u32),
}

impl Seed {
    pub fn value(self) -> u32 {
        match self {
            Self::Live(n) | Self::Echo(n) | Self::Buffered(n) => n,
        }
    }
}

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum SampleError {
    MissedClose,
    LoadIncomplete,
    WrongTick,
}

impl Inputs {
    /// A mission can seed the generator twice before the writer has a
    /// filename. Each value still takes effect immediately, even when the
    /// bounded V1 preamble is full.
    pub fn seed(&mut self, live: u32, replay: Option<u32>, writing: bool) -> Seed {
        let value = replay.unwrap_or(live);
        if writing {
            Seed::Echo(value)
        } else if self.pending != 0
            && let Some(slot) = self.seeds.get_mut(self.used as usize)
        {
            *slot = value;
            self.used += 1;
            Seed::Buffered(value)
        } else {
            Seed::Live(value)
        }
    }

    pub fn begin(&mut self) {
        self.pending = 1;
        self.used = 0;
    }

    /// A retry takes its progress snapshot before checking the map. A
    /// failed open must leave the next visit free to take its own snapshot.
    pub fn discard_pending(&mut self) {
        self.pending = 0;
        self.used = 0;
    }

    pub fn open(&mut self) -> &[u32] {
        let size = self.used as usize;
        self.tick = 0;
        self.publishing = 0;
        self.discard_pending();
        &self.seeds[..size]
    }

    /// The close marker is a boundary after the last input. A close at
    /// zero means that the visit has no requested close.
    pub fn advance(
        &mut self,
        close: u32,
        delivered: u32,
        batches: u32,
    ) -> Result<u32, SampleError> {
        if close != 0 && self.tick >= close {
            return Err(SampleError::MissedClose);
        }
        if self.tick == 0 && delivered != batches {
            return Err(SampleError::LoadIncomplete);
        }
        self.tick = self.tick.checked_add(1).ok_or(SampleError::WrongTick)?;
        self.publishing = 1;
        Ok(self.tick)
    }

    /// Sampled time can be adjusted by the game during binding. Write the
    /// live clocks at publication, replacing only the two action words.
    pub fn publish(&mut self, mut live: Input, recorded: Option<Input>) -> Option<Input> {
        if core::mem::take(&mut self.publishing) == 0 {
            return None;
        }
        live.tick = self.tick;
        if let Some(recorded) = recorded {
            live.actions = recorded.actions;
        }
        Some(live)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn early_seeds_keep_order_even_when_the_values_disagree() {
        let mut state = Inputs::default();
        assert_eq!(state.seed(7, None, false), Seed::Live(7));
        state.begin();
        for n in [1111, u32::MAX, 2, 3, 4, 5, 6, 7] {
            assert_eq!(state.seed(n, None, false), Seed::Buffered(n));
        }
        assert_eq!(state.seed(8, None, false).value(), 8);
        assert_eq!(state.open(), &[1111, u32::MAX, 2, 3, 4, 5, 6, 7]);
        state.begin();
        state.seed(1111, Some(0), false);
        state.seed(3, Some(u32::MAX), false);
        assert_eq!(state.open(), &[0, u32::MAX]);
        assert_eq!(state.seed(11, Some(42), true), Seed::Echo(42));
        assert_eq!(state.seed(9, None, true), Seed::Echo(9));
        state.begin();
        assert!(state.open().is_empty());
    }
    #[test]
    fn aborted_retry_cannot_supply_a_later_header_or_seeds() {
        let mut state = Inputs::default();
        state.begin();
        assert_eq!(state.seed(1, None, false), Seed::Buffered(1));
        state.discard_pending();
        assert_eq!(state.pending, 0);
        assert_eq!(state.seed(2, None, false), Seed::Live(2));
        assert!(state.open().is_empty());
        state.begin();
        assert_eq!(state.seed(3, None, false), Seed::Buffered(3));
        assert_eq!(state.open(), &[3]);
    }

    #[test]
    fn publication_is_once_after_loading_and_before_close() {
        let mut state = Inputs::default();
        let live = Input {
            clock: 10,
            other: 11,
            delta: 2,
            actions: [7, 8],
            ..Input::default()
        };
        let recorded = Input {
            tick: 1,
            clock: 8,
            other: 9,
            delta: 3,
            actions: [42, 0],
        };
        assert_eq!(state.advance(1, 2, 3), Err(SampleError::LoadIncomplete));
        assert_eq!(state.publish(live, None), None);
        assert_eq!(state.advance(1, 3, 3), Ok(1));
        assert_eq!(
            state.publish(live, Some(recorded)),
            Some(Input {
                tick: 1,
                actions: [42, 0],
                ..live
            })
        );
        assert_eq!(state.publish(live, None), None);
        assert_eq!(state.advance(1, 0, 0), Err(SampleError::MissedClose));
        assert_eq!(state.tick, 1);
        assert_eq!(state.advance(0, 0, 3), Ok(2));
        assert_eq!(state.publish(live, None), Some(Input { tick: 2, ..live }));
    }
}
