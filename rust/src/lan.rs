//! A pair of pilots submits an ordered stream of game decisions in each
//! direction. An item names its visit and its sample (or load boundary).
//! The receiver checks the phase again when the game consumes the item.
//! Nothing in the protocol refers to a host address, file or saved game.
#![forbid(unsafe_code)]

pub mod address;
pub mod commands;
pub mod greeting;
pub mod lobby;
pub mod pacing;
pub mod pause;
pub mod queue;
pub mod results;
pub mod setup;

// Version 4 adds custom PA offers identified by map contents.
pub const PROTOCOL: u8 = 4;
pub const WORDS: usize = 32;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
#[repr(u8)]
pub enum Kind {
    Setup = 1,
    Start,
    Seed,
    Batch,
    Ready,
    Clock,
    Actions,
    Map,
    Decision,
    Resume,
    State,
    Result,
    Closed,
    Cancel,
    Boundary,
    Offer,
    Vote,
    Withdraw,
    Launch,
    Board,
}

impl Kind {
    fn decode(value: u8) -> Option<Self> {
        use Kind::*;
        [
            Setup, Start, Seed, Batch, Ready, Clock, Actions, Map, Decision, Resume, State, Result,
            Closed, Cancel, Boundary, Offer, Vote, Withdraw, Launch, Board,
        ]
        .get(usize::from(value.checked_sub(1)?))
        .copied()
    }
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Failure {
    Invalid,
    Conflict,
    Unexpected,
    Mismatch(Kind),
    Timeout,
    Disconnected,
    Cancelled,
    Version,
    NoBuildReply,
    Socket,
    Lookup,
    Route,
    Shared,
}

pub type Result<T> = core::result::Result<T, Failure>;

impl Failure {
    pub fn message(self) -> &'static core::ffi::CStr {
        match self {
            Self::Socket => c"COULD NOT OPEN A LAN SOCKET.\nIS ANOTHER GAME ALREADY HOSTING?",
            Self::Lookup => {
                c"NO LOCAL ADDRESS FOUND FOR THIS NAME.\nCHECK THE NAME OR ENTER THE HOST'S IP."
            }
            Self::Route => {
                c"NO LOCAL ROUTE TO THIS ADDRESS.\nTRY ANOTHER IP SHOWN IN THE HOST LOBBY."
            }
            Self::Shared => {
                c"LAN PLAY NEEDS THE ORIGINAL SHARED GAME DATA.\nCHECK MISSIONS/GLBLDATA."
            }
            Self::Version => {
                c"INCOMPATIBLE LAN PROTOCOL OR MISSING BUILD ID.\nUSE THE SAME GAME BUILD ON BOTH COMPUTERS."
            }
            Self::NoBuildReply => {
                c"NO LOBBY REPLY FROM THE OTHER BUILD.\nTRY THE SAME GAME BUILD ON BOTH COMPUTERS."
            }
            Self::Timeout => {
                c"NO REPLY FROM THE OTHER PLAYER.\nCHECK THE ADDRESS AND LAN CONNECTION."
            }
            Self::Disconnected => c"THE OTHER PLAYER LEFT OR THE CONNECTION WAS LOST.",
            Self::Cancelled => c"THE MATCH WAS CANCELLED.",
            Self::Mismatch(Kind::Setup) => c"THE MAP OR SHARED GAME DATA HAS CHANGED.",
            Self::Mismatch(Kind::Start | Kind::Seed | Kind::Batch | Kind::Ready) => {
                c"THE GAMES DISAGREED DURING SETUP.\nCHECK BOTH INSTALLATIONS."
            }
            Self::Mismatch(_) => c"THE TWO GAMES WENT OUT OF SYNC.\nTHE MATCH HAS ENDED.",
            Self::Invalid | Self::Unexpected | Self::Conflict => {
                c"THE OTHER GAME SENT UNEXPECTED DATA.\nTHE CONNECTION WAS CLOSED."
            }
        }
    }
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct Item {
    pub kind: Kind,
    pub visit: u32,
    pub index: u32,
    count: u8,
    words: [u32; WORDS],
}

impl Item {
    pub fn new(kind: Kind, visit: u32, index: u32, data: &[u32]) -> Result<Self> {
        if visit == 0 || data.len() > WORDS {
            return Err(Failure::Invalid);
        }
        let mut words = [0; WORDS];
        words[..data.len()].copy_from_slice(data);
        Ok(Self {
            kind,
            visit,
            index,
            count: data.len() as u8,
            words,
        })
    }

    fn body(&self, kind: Kind, visit: u32, index: u32) -> Result<&[u32]> {
        if (self.kind, self.visit, self.index) != (kind, visit, index) {
            return Err(Failure::Unexpected);
        }
        Ok(&self.words[..self.count as usize])
    }

    pub fn read<const N: usize>(&self, kind: Kind, visit: u32, index: u32) -> Result<[u32; N]> {
        self.body(kind, visit, index)?
            .try_into()
            .map_err(|_| Failure::Invalid)
    }
}

/// Escape belongs to the match. In a split keyboard setup it reaches
/// both players even if only one map is polling its pilot's actions.
pub fn actions(local_slot: u32, local: u32, other: u32) -> Result<[u32; 2]> {
    use crate::input::published::ESCAPE;
    const ALLOWED: u32 = 0xfffc_0000 | ESCAPE;
    if local_slot > 1 || (local | other) & !ALLOWED != 0 {
        return Err(Failure::Invalid);
    }
    let pause = (local | other) & ESCAPE;
    let mut both = [local | pause, other | pause];
    if local_slot == 1 {
        both.swap(0, 1);
    }
    Ok(both)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn players_can_tell_which_stage_stopped() {
        for error in [
            Failure::Disconnected,
            Failure::Timeout,
            Failure::Cancelled,
            Failure::Version,
            Failure::NoBuildReply,
            Failure::Shared,
            Failure::Socket,
            Failure::Lookup,
            Failure::Route,
            Failure::Mismatch(Kind::Ready),
        ] {
            assert!(!error.message().is_empty());
        }
    }
    use crate::input::published::{ESCAPE, GUN, HEAVY};

    #[test]
    fn only_a_shared_pause_combines_the_pilots() {
        assert_eq!(actions(1, GUN, HEAVY), Ok([HEAVY, GUN]));
        assert_eq!(
            actions(0, GUN, HEAVY | ESCAPE),
            Ok([GUN | ESCAPE, HEAVY | ESCAPE])
        );
        assert_eq!(actions(1, ESCAPE, ESCAPE), Ok([ESCAPE; 2]));
        assert!(actions(2, 0, 0).is_err());
        assert!(actions(0, 0, 1).is_err());
    }

    #[test]
    fn a_valid_command_still_needs_the_expected_phase_visit_sample_and_width() {
        let c = Item::new(Kind::Actions, 1, 3, &[GUN]).unwrap();
        assert_eq!(c.read(Kind::Actions, 1, 3), Ok([GUN]));
        for (kind, visit, tick) in [
            (Kind::Map, 1, 3),
            (Kind::Actions, 2, 3),
            (Kind::Actions, 1, 4),
        ] {
            assert_eq!(c.read::<1>(kind, visit, tick), Err(Failure::Unexpected));
        }
        assert_eq!(c.read::<2>(Kind::Actions, 1, 3), Err(Failure::Invalid));
        assert!(Item::new(Kind::Batch, 1, 0, &[0; WORDS + 1]).is_err());
    }
}
