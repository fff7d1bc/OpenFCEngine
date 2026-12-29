//! Two local pilots, from publication until the actor sweep.
//! None of these keys are memory addresses. The game's target IDs change
//! while a pilot is hidden and reach zero before the sweep.
#![forbid(unsafe_code)]

use crate::recovery;
use core::num::{NonZeroU16, NonZeroU32, NonZeroU64};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(C)]
pub struct Spawn {
    pub position: [i32; 3],
    pub heading: i16,
}

/// The local side chosen when a player enters the mission.
#[repr(transparent)]
pub struct Slot(u8);
impl Slot {
    pub fn index(self) -> u8 {
        self.0
    }
}

/// A capability for one publication, including across nested game calls.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Pilot {
    actor: NonZeroU32,
    block: NonZeroU32,
    generation: NonZeroU64,
    slot: usize,
}

impl Pilot {
    pub fn actor(self) -> u32 {
        self.actor.get()
    }
    pub fn block(self) -> u32 {
        self.block.get()
    }
    #[cfg(any(test, feature = "module-tests"))]
    pub fn generation(self) -> u64 {
        self.generation.get()
    }
    pub fn slot(self) -> Slot {
        Slot(self.slot as u8)
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Phase {
    Spawning,
    Playing(Spawn),
    Waiting(Spawn, NonZeroU16),
    Restoring(Spawn),
    Departing,
}

#[derive(Debug, PartialEq, Eq)]
pub enum Turn {
    Control,
    Wait(u16),
    Restore { remaining: u16, spawn: Spawn },
    Inactive,
}

#[derive(Debug, PartialEq, Eq)]
pub enum Error {
    Busy,
    NoMission,
    AlreadyOpen,
    StillOccupied,
    InvalidKey,
    InvalidSlot,
    InUse,
    GenerationExhausted,
    Stale,
    InvalidTransition,
}

type Result<T> = core::result::Result<T, Error>;

struct Player {
    pilot: Pilot,
    phase: Phase,
}

/// Releasing the body invalidates its generation immediately. Other release
/// callbacks still see the published key until the entire sweep finishes.
#[derive(Default)]
enum Seat {
    #[default]
    Empty,
    Bound(Player),
    Released(NonZeroU32),
}

impl Seat {
    fn pilot(&self) -> Option<Pilot> {
        match self {
            Self::Bound(player) => Some(player.pilot),
            _ => None,
        }
    }
}

#[derive(Default)]
pub struct Roster {
    last: u64,
    open: bool,
    seats: [Seat; 2],
}

impl Roster {
    pub const fn new() -> Self {
        Self {
            last: 0,
            open: false,
            seats: [Seat::Empty, Seat::Empty],
        }
    }

    pub fn begin(&mut self) -> Result<()> {
        if self.open {
            return Err(Error::AlreadyOpen);
        }
        self.open = true;
        Ok(())
    }

    pub fn end(&mut self) -> Result<()> {
        if !self.open {
            return Err(Error::NoMission);
        }
        if self.seats.iter().any(|seat| seat.pilot().is_some()) {
            return Err(Error::StillOccupied);
        }
        self.shutdown();
        Ok(())
    }

    /// The window can close after its arena has already gone away.
    pub fn shutdown(&mut self) {
        self.open = false;
        self.seats = [Seat::Empty, Seat::Empty];
    }

    pub fn key(&self, side: u32) -> u32 {
        match self.seats.get(side as usize) {
            Some(Seat::Bound(player)) => player.pilot.actor(),
            Some(Seat::Released(actor)) => actor.get(),
            _ => 0,
        }
    }

    pub fn clear(&mut self, side: u32) {
        let seat = &mut self.seats[side as usize];
        if matches!(seat, Seat::Released(_)) {
            *seat = Seat::Empty;
        }
    }

    /// Isolated scene tests can publish a key without constructing a pilot.
    #[cfg(any(test, feature = "module-tests"))]
    pub fn seed(&mut self, side: u32, actor: u32) {
        let seat = &mut self.seats[side as usize];
        assert!(seat.pilot().is_none());
        *seat = NonZeroU32::new(actor).map_or(Seat::Empty, Seat::Released);
    }

    pub fn publish(&mut self, actor: u32, block: u32, preferred: i8) -> Result<Pilot> {
        if !self.open {
            return Err(Error::NoMission);
        }
        let actor = NonZeroU32::new(actor).ok_or(Error::InvalidKey)?;
        let block = NonZeroU32::new(block).ok_or(Error::InvalidKey)?;
        // Actors and their player blocks share one arena. Neither key can
        // name any allocation still owned by the other local player.
        let used = |key| {
            self.seats
                .iter()
                .filter_map(Seat::pilot)
                .any(|p| p.actor == key || p.block == key)
        };
        if actor == block || used(actor) || used(block) {
            return Err(Error::InvalidKey);
        }
        let free = |i: usize| matches!(self.seats[i], Seat::Empty);
        let slot = match preferred {
            0 | 1 if free(preferred as usize) => preferred as usize,
            -1..=1 => (0..2).find(|&i| free(i)).ok_or(Error::InUse)?,
            _ => return Err(Error::InvalidSlot),
        };
        let generation = self
            .last
            .checked_add(1)
            .and_then(NonZeroU64::new)
            .ok_or(Error::GenerationExhausted)?;
        self.last = generation.get();
        let pilot = Pilot {
            actor,
            block,
            generation,
            slot,
        };
        self.seats[slot] = Seat::Bound(Player {
            pilot,
            phase: Phase::Spawning,
        });
        Ok(pilot)
    }

    pub fn lookup(&self, actor: u32) -> Option<Pilot> {
        self.seats
            .iter()
            .filter_map(Seat::pilot)
            .find(|p| p.actor() == actor)
    }

    #[cfg(any(test, feature = "module-tests"))]
    pub fn owner(&self, actor: u32, block: u32, generation: u64) -> Result<Pilot> {
        self.lookup(actor)
            .filter(|p| p.block.get() == block && p.generation() == generation)
            .ok_or(Error::Stale)
    }

    fn phase(&mut self, pilot: Pilot) -> Result<&mut Phase> {
        match &mut self.seats[pilot.slot] {
            Seat::Bound(player) if player.pilot == pilot => Ok(&mut player.phase),
            _ => Err(Error::Stale),
        }
    }

    pub fn release(&mut self, pilot: Pilot) -> Result<()> {
        let seat = &mut self.seats[pilot.slot];
        if seat.pilot() != Some(pilot) {
            return Err(Error::Stale);
        }
        *seat = Seat::Released(pilot.actor);
        Ok(())
    }

    pub fn created(&mut self, pilot: Pilot, spawn: Spawn) -> Result<()> {
        let phase = self.phase(pilot)?;
        if *phase != Phase::Spawning {
            return Err(Error::InvalidTransition);
        }
        *phase = Phase::Playing(spawn);
        Ok(())
    }

    pub fn depart(&mut self, pilot: Pilot) -> Result<()> {
        *self.phase(pilot)? = Phase::Departing;
        Ok(())
    }

    /// Only call after the world's end guard accepted the loss. A script
    /// can clear that guard and cause another loss while already waiting.
    pub fn wait(&mut self, pilot: Pilot, effects: bool) -> Result<u16> {
        let phase = self.phase(pilot)?;
        let spawn = match *phase {
            Phase::Playing(s) | Phase::Waiting(s, _) | Phase::Restoring(s) => s,
            _ => return Err(Error::InvalidTransition),
        };
        let delay = NonZeroU16::new(recovery::delay(effects)).ok_or(Error::InvalidTransition)?;
        *phase = Phase::Waiting(spawn, delay);
        Ok(delay.get())
    }

    pub fn advance(&mut self, pilot: Pilot, elapsed: u32) -> Result<Turn> {
        let phase = self.phase(pilot)?;
        match *phase {
            Phase::Playing(_) => Ok(Turn::Control),
            Phase::Waiting(spawn, clock) => {
                let remaining = recovery::countdown(clock.get(), elapsed).remaining;
                if let Some(next) = NonZeroU16::new(remaining).filter(|v| v.get() as i16 > 0) {
                    *phase = Phase::Waiting(spawn, next);
                    Ok(Turn::Wait(remaining))
                } else {
                    *phase = Phase::Restoring(spawn);
                    Ok(Turn::Restore { remaining, spawn })
                }
            }
            _ => Ok(Turn::Inactive),
        }
    }

    pub fn restored(&mut self, pilot: Pilot) -> Result<()> {
        let phase = self.phase(pilot)?;
        let Phase::Restoring(spawn) = *phase else {
            return Err(Error::InvalidTransition);
        };
        *phase = Phase::Playing(spawn);
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    const START: Spawn = Spawn {
        position: [-1, 0, i32::MIN],
        heading: i16::MIN,
    };

    #[test]
    fn a_released_seat_is_unavailable_until_the_sweep_finishes() {
        let mut r = Roster::new();
        assert_eq!(r.publish(1, 2, -1), Err(Error::NoMission));
        r.begin().unwrap();
        assert_eq!(r.begin(), Err(Error::AlreadyOpen));
        assert_eq!(r.publish(0, 2, 0), Err(Error::InvalidKey));
        assert_eq!(r.publish(1, 2, 2), Err(Error::InvalidSlot));
        let a = r.publish(1, 2, 1).unwrap();
        assert_eq!(a.block(), 2);
        for (actor, block) in [(3, 0), (3, 3), (1, 4), (3, 2), (2, 4), (3, 1)] {
            assert_eq!(r.publish(actor, block, 0), Err(Error::InvalidKey));
        }
        let b = r.publish(3, 4, 1).unwrap();
        assert_eq!((a.slot().index(), b.slot().index()), (1, 0));
        assert_eq!(r.publish(5, 6, -1), Err(Error::InUse));
        assert_eq!(r.owner(1, 4, a.generation()), Err(Error::Stale));
        assert_eq!(r.lookup(1), Some(a));
        assert_eq!([r.key(2), r.key(u32::MAX)], [0, 0]);
        // A reset cannot conceal an unfinished release.
        r.clear(1);
        assert_eq!(r.key(1), a.actor());
        assert_eq!(r.end(), Err(Error::StillOccupied));
        r.release(a).unwrap();
        assert_eq!(r.lookup(a.actor()), None);
        assert_eq!(r.key(1), a.actor());
        assert_eq!(r.publish(5, 6, -1), Err(Error::InUse));
        r.clear(1);
        let c = r.publish(5, 6, -1).unwrap();
        assert_eq!(c.slot().index(), 1);
        r.release(c).unwrap();
        r.release(b).unwrap();
        r.end().unwrap();
    }

    #[test]
    fn old_callbacks_cannot_touch_a_reused_slot() {
        let mut r = Roster::new();
        r.begin().unwrap();
        let old = r.publish(1, 2, -1).unwrap();
        r.created(old, START).unwrap();
        r.wait(old, true).unwrap();
        r.release(old).unwrap();
        assert_eq!(r.release(old), Err(Error::Stale));
        r.end().unwrap();
        r.begin().unwrap();
        let new = r.publish(1, 2, -1).unwrap();
        assert_ne!(old.generation(), new.generation());
        assert_eq!(r.owner(1, 2, old.generation()), Err(Error::Stale));
        assert_eq!(r.owner(1, 2, new.generation()), Ok(new));
        assert_eq!(r.release(old), Err(Error::Stale));
        assert_eq!(r.advance(old, 1), Err(Error::Stale));
        assert_eq!(r.wait(old, true), Err(Error::Stale));
        assert_eq!(r.advance(new, 1), Ok(Turn::Inactive));
        r.shutdown();
        assert_eq!(r.lookup(1), None);
        r.last = u64::MAX;
        r.begin().unwrap();
        assert_eq!(r.publish(1, 2, 0), Err(Error::GenerationExhausted));
    }

    #[test]
    fn assault_and_crime_war_cannot_share_a_return() {
        let mut r = Roster::new();
        r.begin().unwrap();
        let p = r.publish(1, 2, -1).unwrap();
        assert_eq!(r.wait(p, false), Err(Error::InvalidTransition));
        r.created(p, START).unwrap();
        for (effects, elapsed, remaining) in [(true, 1, 0), (false, 7, 0xfffa)] {
            let delay = r.wait(p, effects).unwrap();
            assert_eq!(r.advance(p, u32::from(delay) - 1), Ok(Turn::Wait(1)));
            assert_eq!(
                r.advance(p, elapsed),
                Ok(Turn::Restore {
                    remaining,
                    spawn: START
                })
            );
            assert_eq!(r.advance(p, 1), Ok(Turn::Inactive));
            r.restored(p).unwrap();
            assert_eq!(r.advance(p, 1), Ok(Turn::Control));
        }
        r.depart(p).unwrap();
        assert_eq!(r.wait(p, true), Err(Error::InvalidTransition));
        assert_eq!(r.restored(p), Err(Error::InvalidTransition));
        assert_eq!(r.advance(p, 1200), Ok(Turn::Inactive));
        r.release(p).unwrap();
        r.end().unwrap();
    }
}
