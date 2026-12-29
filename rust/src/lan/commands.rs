//! Each keyboard or pad has its own command sequence. Turns belong to the host.
//! A datagram ACK only promises delivery. A turn says how many commands the
//! host actually used and what both copies of the world should simulate.
use super::{Failure, Item, Kind, Result, actions};
use crate::input::{Actions, published};
use alloc::collections::VecDeque;

pub mod timing;

pub type Clock = [u32; 3];

// The reliable window has 32 items. Leave room for state reports, clocks
// and a control boundary even if one direction temporarily goes quiet.
const HISTORY: usize = 16;
const MAX_ABSENCE: u32 = 12;
const COAST: u32 = 2;
pub const STRAIGHT_HOLD: u32 = 4;
const MOVEMENT: u32 = Actions::FORWARD
    | Actions::BACKWARD
    | Actions::LEFT
    | Actions::RIGHT
    | Actions::TURN_LEFT
    | Actions::TURN_RIGHT;
// Fire and heavy are continuous. These buttons have edge or chord semantics.
// A gap must not turn a single hold into a second purchase, camera change,
// transformation, jump or special detonation when the same level reappears.
const LATCHED: u32 = published::USE
    | published::SPECIAL
    | published::JUMP
    | published::ESCAPE
    | Actions::TARGET
    | Actions::MAP
    | Actions::CAMERA;
// Some specials fire on a held level. Jump also changes how a hovering
// pilot steers. Guessing a release for either can suppress a real control
// for the rest of the hold.
const REQUIRE_LEVEL: u32 = published::USE | Actions::TARGET | published::SPECIAL | published::JUMP;

// A brief interruption during a straight run should not stop the pilot.
// Continuing to turn can leave the pilot facing the wrong way. Keep
// the shorter limit for steering, strafing and button combinations.
fn movement_limit(held: u32) -> u32 {
    match held {
        Actions::FORWARD | Actions::BACKWARD => STRAIGHT_HOLD,
        _ => COAST,
    }
}

// A weapon may still be cooling down on the first press and ready on
// the second held sample. Keep that real sample if it exists. If the
// next command is already a release, never extend the tap.
fn needs_follow_up(before: u32, after: u32) -> bool {
    let changed = before ^ after;
    changed & LATCHED != 0 || changed & after & (published::GUN | published::HEAVY) != 0
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Turn {
    pub through: u32,
    pub host: u32,
    pub guest: u32,
    pub clock: Clock,
}

impl Turn {
    pub fn packet(self, visit: u32, at: u32, phase: u32, epoch: u32) -> Result<Item> {
        let [play, real, delta] = self.clock;
        Item::new(
            Kind::Clock,
            visit,
            at,
            &[
                phase,
                epoch,
                self.through,
                self.host,
                self.guest,
                play,
                real,
                delta,
            ],
        )
    }

    pub fn pair(self, host_seat: u32) -> Result<[u32; 2]> {
        actions(host_seat, self.host, self.guest)
    }
}

/// Both peers maintain the same prefix. The guest can have a longer tail.
/// A control boundary retires that tail explicitly and never reuses IDs.
#[derive(Default)]
pub struct Line {
    pub epoch: u32,
    pub through: u32,
    pub missing: u32,
    issued: u32,
    pending: VecDeque<u32>,
    previous: Option<u32>,
    settling: bool,
    disarmed: u32,
}

impl Line {
    pub fn can_sample(&self) -> bool {
        self.pending.len() < HISTORY
    }

    pub fn queued(&self) -> bool {
        !self.pending.is_empty()
    }

    /// The last known direction expired. We cannot tell whether the
    /// guest has already released it until the next real command arrives.
    pub fn motion_cut(&self) -> bool {
        self.previous
            .is_some_and(|word| word & MOVEMENT != 0 && self.missing > movement_limit(word))
    }

    pub fn must_wait(&self) -> bool {
        // Use also means walk slowly. Use + Target changes form. Releasing
        // either by guess can turn a chord into a purchase, change target
        // or make a walking pilot run. Require the actual next level.
        self.previous.is_none_or(|held| held & REQUIRE_LEVEL != 0) || self.missing >= MAX_ABSENCE
    }

    pub fn push(&mut self, word: u32) -> Result<()> {
        if !self.can_sample() {
            return Err(Failure::Unexpected);
        }
        actions(0, word, 0)?;
        self.issued = self.issued.checked_add(1).ok_or(Failure::Unexpected)?;
        self.pending.push_back(word);
        Ok(())
    }

    pub fn propose(&mut self, visit: u32, phase: u32, word: u32) -> Result<Item> {
        self.push(word)?;
        Item::new(
            Kind::Actions,
            visit,
            self.issued,
            &[phase, self.epoch, word],
        )
    }

    pub fn receive(&mut self, item: &Item, visit: u32, phase: u32) -> Result<()> {
        let next = self.issued.checked_add(1).ok_or(Failure::Unexpected)?;
        let [remote, epoch, word] = item.read(Kind::Actions, visit, next)?;
        if remote != phase || epoch != self.epoch {
            return Err(Failure::Unexpected);
        }
        self.push(word)
    }

    // Consume a run of identical levels and at most one transition. Drop
    // redundant holds first so that a release queued behind them is prompt.
    // Taking whole words keeps genuine chords and never combines separate taps.
    fn covered(&self) -> usize {
        // The original button latch distinguishes first-down from held
        // and first-up from released. Preserve both samples on each side
        // of a change, or a second tap may no longer toggle the map.
        if self.settling || self.previous.is_none() {
            return self.pending.len().min(1);
        }
        let mut last = self.previous;
        let mut changed = false;
        for (i, &word) in self.pending.iter().enumerate() {
            if Some(word) != last {
                if changed {
                    return i;
                }
                if last.is_some_and(|prior| needs_follow_up(prior, word)) {
                    return i + 1;
                }
                last = Some(word);
                changed = true;
            }
        }
        self.pending.len()
    }

    fn apply(&mut self, count: usize, playing: bool) -> Result<u32> {
        if count == 0 {
            if !playing || self.must_wait() {
                return Err(Failure::Unexpected);
            }
            self.missing += 1;
            let held = self.previous.unwrap();
            self.disarmed |= held & LATCHED;
            return Ok(if self.missing <= movement_limit(held) {
                held & MOVEMENT
            } else {
                0
            });
        }
        if count > self.pending.len() || (count > 1 && (!playing || count > self.covered())) {
            return Err(Failure::Unexpected);
        }
        let word = self.pending[count - 1];
        self.pending.drain(..count);
        self.through += count as u32;
        self.settling = needs_follow_up(self.previous.unwrap_or(0), word);
        self.previous = Some(word);
        self.disarmed &= word;
        self.missing = 0;
        Ok(word & !self.disarmed)
    }

    pub fn take_local(&mut self) -> Result<u32> {
        if !self.queued() {
            return Err(Failure::Unexpected);
        }
        self.apply(self.covered(), true)
    }

    /// The host never predicts a shot. Board and opening inputs have to
    /// be present. During play a brief silence can carry movement only.
    pub fn decide(&mut self, host: u32, clock: Clock, playing: bool) -> Result<Turn> {
        actions(0, host, 0)?;
        let count = if playing { self.covered() } else { 1 };
        let guest = self.apply(count, playing)?;
        Ok(Turn {
            through: self.through,
            host,
            guest,
            clock,
        })
    }

    pub fn accept(
        &mut self,
        item: &Item,
        visit: u32,
        at: u32,
        phase: u32,
        playing: bool,
    ) -> Result<Turn> {
        let [remote, epoch, through, host, guest, play, real, delta] =
            item.read(Kind::Clock, visit, at)?;
        if remote != phase || epoch != self.epoch || through < self.through {
            return Err(Failure::Unexpected);
        }
        if !(1..=60).contains(&delta) {
            return Err(Failure::Invalid);
        }
        actions(0, host, guest)?;
        if self.apply((through - self.through) as usize, playing)? != guest {
            return Err(Failure::Mismatch(Kind::Actions));
        }
        Ok(Turn {
            through,
            host,
            guest,
            clock: [play, real, delta],
        })
    }

    pub fn boundary(&self, phase: u32) -> [u32; 4] {
        [phase, self.epoch, self.issued, self.through]
    }

    pub fn retire(&mut self, phase: u32, peer: [u32; 4]) -> Result<u32> {
        if self.boundary(phase) != peer {
            return Err(Failure::Mismatch(Kind::Boundary));
        }
        self.discard()
    }

    pub fn discard(&mut self) -> Result<u32> {
        let count = self.issued - self.through;
        self.epoch = self.epoch.checked_add(1).ok_or(Failure::Unexpected)?;
        self.pending.clear();
        self.through = self.issued;
        self.previous = None;
        self.settling = false;
        self.missing = 0;
        self.disarmed = 0;
        Ok(count)
    }
}

#[cfg(test)]
mod tests;
