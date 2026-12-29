//! One mission runs on the game thread. Release the roster before *any*
//! call into the game, including synchronous effects and mission scripts.
pub(crate) use crate::exclusive::State;
use crate::lifetime::{Error, Pilot, Roster};

pub mod codes;
pub mod flow;
pub mod level;
pub mod phase;

pub struct Store(State<Roster>);
pub type Result<T> = core::result::Result<T, Error>;

impl Store {
    pub const fn new() -> Self {
        Self(State::new(Roster::new()))
    }

    pub fn access<T>(&self, operation: impl FnOnce(&mut Roster) -> Result<T>) -> Result<T> {
        self.0.try_with(operation).ok_or(Error::Busy)?
    }

    pub fn check(&self, pilot: Pilot) -> Result<()> {
        self.access(|roster| {
            if roster.lookup(pilot.actor()) == Some(pilot) {
                Ok(())
            } else {
                Err(Error::Stale)
            }
        })
    }
}

/// Only the bindings can create or release a live pilot. Gameplay can read
/// the published key and the end-of-mission sweep can clear released slots.
/// Copy keys out before invoking any callback, including a second lookup.
pub struct Published<'a>(&'a Store);

impl Store {
    pub fn published(&self) -> Published<'_> {
        Published(self)
    }
}

impl Published<'_> {
    pub fn key(self, side: u32) -> u32 {
        self.0
            .access(|roster| Ok(roster.key(side)))
            .expect("nested player lookup")
    }

    fn clear(self, side: u32) {
        self.0
            .access(|roster| {
                roster.clear(side);
                Ok(())
            })
            .expect("nested player reset")
    }

    #[cfg(any(test, feature = "module-tests"))]
    pub fn seed(self, side: u32, actor: u32) {
        self.0
            .access(|roster| {
                roster.seed(side, actor);
                Ok(())
            })
            .unwrap()
    }
}

impl<'a> crate::records::Records<'a> {
    fn players(self) -> Published<'a> {
        #[cfg(not(test))]
        return crate::bindings::published();
        #[cfg(test)]
        self.pilots.published()
    }

    pub fn player_key(self, side: u32) -> u32 {
        self.players().key(side)
    }

    pub fn clear_player(self, side: u32) {
        self.players().clear(side)
    }

    #[cfg(test)]
    pub fn set_player(self, side: u32, actor: u32) {
        self.players().seed(side, actor)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn reentrant_access_fails_without_losing_the_first_borrow() {
        let store = Store::new();
        store
            .access(|roster| {
                roster.begin()?;
                assert_eq!(store.access(Roster::end), Err(Error::Busy));
                roster.end()
            })
            .unwrap();
        assert_eq!(store.access(Roster::end), Err(Error::NoMission));
        store.access(Roster::begin).unwrap();
        let pilot = store.access(|r| r.publish(1, 2, -1)).unwrap();
        store.check(pilot).unwrap();
        store.access(|r| r.release(pilot)).unwrap();
        assert_eq!(store.check(pilot), Err(Error::Stale));
        store.access(Roster::end).unwrap();
    }
}
