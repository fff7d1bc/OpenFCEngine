//! One mission runs on the game thread. Release the roster before *any*
//! call into the game, including synchronous effects and mission scripts.
pub(crate) use crate::exclusive::State;
use crate::lifetime::{Error, Pilot, Roster};

pub(crate) mod assault;
pub mod codes;
pub mod flow;
pub mod level;
pub(crate) mod loadout;
pub mod phase;

/// An archive may open before the roster is built and outlive its sweep.
/// Device ownership and presentation can change without exchanging actors.
#[derive(Clone, Copy)]
struct Local {
    focus: Option<u32>,
    owner: Option<u32>,
}

pub struct Store {
    roster: State<Roster>,
    local: State<Local>,
    grants: State<assault::Grants>,
}
pub type Result<T> = core::result::Result<T, Error>;

impl Store {
    pub const fn new() -> Self {
        Self {
            roster: State::new(Roster::new()),
            grants: State::new(assault::Grants::EMPTY),
            local: State::new(Local {
                focus: None,
                owner: None,
            }),
        }
    }

    pub fn access<T>(&self, operation: impl FnOnce(&mut Roster) -> Result<T>) -> Result<T> {
        self.roster.try_with(operation).ok_or(Error::Busy)?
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

    /// Crime War partners share health and can see each other's bearings.
    /// Use the live signed count here. Setup and travel have their own
    /// rules that require exactly two players.
    pub(crate) fn cooperative(self) -> bool {
        use crate::actors::{PLAYER_COUNT, SESSION, SESSION_MODE};
        self.u32(PLAYER_COUNT) as i32 > 1 && self.u32(self.u32(SESSION) + SESSION_MODE) == 0
    }

    /// Fetch only a copy. A listener, HUD or input callback can run while
    /// the front end is inspecting the visit or a pilot is being published.
    fn local(self) -> Local {
        self.players().0.local.try_with(|v| *v).unwrap()
    }

    pub(crate) fn focused(self) -> Option<u32> {
        self.local().focus
    }

    pub(crate) fn controlled_pilot(self) -> Option<u32> {
        self.local().owner
    }

    pub(crate) fn set_local(self, focus: Option<u32>, owner: Option<u32>) {
        let selection = Local {
            focus: focus.filter(|&slot| slot < 2),
            owner: owner.filter(|&slot| slot < 2),
        };
        self.players().0.local.try_with(|v| *v = selection).unwrap();
    }

    pub fn clear_player(self, side: u32) {
        self.players().clear(side)
    }

    #[cfg(test)]
    pub fn set_player(self, side: u32, actor: u32) {
        self.players().seed(side, actor)
    }
}

#[cfg(all(feature = "module-tests", not(test)))]
#[unsafe(no_mangle)]
extern "C" fn fc_test_local_pilots(focus: i32, owner: i32) {
    // SAFETY: the fixture owns the mission for this synchronous call.
    unsafe {
        crate::records::enter(|r| {
            r.set_local(u32::try_from(focus).ok(), u32::try_from(owner).ok());
            debug_assert_eq!(
                r.focused(),
                (0..=1).contains(&focus).then_some(focus as u32)
            );
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn a_single_player_needs_no_session_to_rule_out_cooperation() {
        use crate::actors::PLAYER_COUNT;
        // The published player count is the last mapped word.
        crate::records::fixture(0x510000, (PLAYER_COUNT - 0x510000 + 4) as usize, |r| {
            for count in [0, 1, u32::MAX] {
                r.set_u32(PLAYER_COUNT, count);
                assert!(!r.cooperative());
            }
        });
    }

    #[test]
    fn changing_the_local_pilot_never_changes_the_roster_or_another_mission() {
        crate::records::fixture(0x490000, 32, |r| {
            r.set_player(0, 100);
            r.set_player(1, 200);
            for (focus, owner) in [(0, 1), (1, 0), (1, 1), (0, 0)] {
                r.set_local(Some(focus), Some(owner));
                r.pilots
                    .access(|_| {
                        assert_eq!(r.focused(), Some(focus));
                        assert_eq!(r.controlled_pilot(), Some(owner));
                        Ok(())
                    })
                    .unwrap();
                assert_eq!([r.player_key(0), r.player_key(1)], [100, 200]);
            }
            crate::records::fixture(0x490000, 32, |inner| {
                assert_eq!(inner.focused(), None);
                assert_eq!(inner.controlled_pilot(), None);
            });
            r.set_local(Some(2), Some(u32::MAX));
            assert_eq!(r.focused(), None);
            assert_eq!(r.controlled_pilot(), None);
        });
    }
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
