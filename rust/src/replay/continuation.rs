//! One process may play two visits. A restart is a replay of the same
//! mission. The airport transfer is the only supported change of archive.
//! Neither case loads a second save into the running game.
#![forbid(unsafe_code)]
use super::Recording;
use crate::profile::progress::{AIRPORT, CAMPAIGN, MISSION, MODE, PLAYERS};

const ASSAULT: u8 = 0;
const CRIME_WAR: u8 = 1;
use crate::mission::phase::{RELOAD, RETRY};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Link {
    Campaign,
    Assault,
    Airport,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Decision {
    Continue,
    Stop(Link),
    Open(Link),
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Error {
    UnexpectedRetry,
    RetrySource,
    Transfer,
    DifferentBuild,
    Destination,
}

fn name(record: &Recording) -> &[u8] {
    let end = record
        .archive
        .iter()
        .position(|&b| b == 0)
        .unwrap_or(record.archive.len());
    &record.archive[..end]
}

fn airport(record: &Recording) -> bool {
    record.progress[MODE] == CRIME_WAR
        && record.progress[MISSION] == AIRPORT
        && record.has_carry != 0
}

impl Recording {
    /// A lone retry can end even for an older file with no carry words.
    /// Before consuming a second file, also verify the installed stock
    /// identity and original campaign slot.
    pub fn restart(
        &self,
        mode: u32,
        phase: u32,
        started: bool,
        following: bool,
        stock: bool,
    ) -> Result<Decision, Error> {
        let link = match (mode, phase) {
            (1, RETRY) => {
                if !started || self.progress[MODE] != CRIME_WAR {
                    return Err(Error::UnexpectedRetry);
                }
                Link::Campaign
            }
            (0, RELOAD) => Link::Assault,
            _ => return Ok(Decision::Continue),
        };
        if !following {
            return Ok(Decision::Stop(link));
        }
        if link == Link::Campaign {
            let slot = self.progress[MISSION];
            if self.custom != 0
                || self.has_carry == 0
                || !stock
                || slot == AIRPORT
                || CAMPAIGN.get(usize::from(slot)).map(|s| s.as_bytes()) != Some(name(self))
            {
                return Err(Error::RetrySource);
            }
        }
        Ok(Decision::Open(link))
    }

    pub fn change(&self, success: bool) -> Result<Decision, Error> {
        if name(self) != b"Lax1" {
            return Ok(Decision::Continue);
        }
        if !success || !airport(self) {
            return Err(Error::Transfer);
        }
        Ok(Decision::Open(Link::Airport))
    }
}

impl Link {
    pub fn accept(self, first: &Recording, next: &Recording) -> Result<(), Error> {
        if first.exe != next.exe {
            return Err(Error::DifferentBuild);
        }
        let same = || {
            first.archive == next.archive && first.sha == next.sha && first.custom == next.custom
        };
        let matched = match self {
            Self::Campaign => {
                same()
                    && next.progress[MODE] == CRIME_WAR
                    && next.progress[MISSION] == first.progress[MISSION]
                    && next.has_carry != 0
            }
            // A new PA round may promote Sky Captain to another difficulty.
            Self::Assault => {
                same()
                    && first.progress[MODE] == ASSAULT
                    && next.progress[MODE] == ASSAULT
                    && first.progress[PLAYERS] == next.progress[PLAYERS]
                    && first.ballot == next.ballot
            }
            Self::Airport => name(next) == b"Lax2" && airport(next),
        };
        if matched {
            Ok(())
        } else {
            Err(Error::Destination)
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn record(name: &str, slot: u8) -> Recording {
        let mut r = Recording::empty();
        r.archive[..name.len()].copy_from_slice(name.as_bytes());
        r.progress[MODE] = CRIME_WAR;
        r.progress[MISSION] = slot;
        r.has_carry = 1;
        r
    }

    #[test]
    fn only_a_successful_first_visit_can_open_the_second_airport() {
        let mut a = record("Lax1", 6);
        let mut b = record("Lax2", 6);
        assert_eq!(a.change(false), Err(Error::Transfer));
        assert_eq!(
            a.restart(1, RETRY, true, true, true),
            Err(Error::RetrySource)
        );
        assert_eq!(a.change(true), Ok(Decision::Open(Link::Airport)));
        assert_eq!(b.change(true), Ok(Decision::Continue));
        assert_eq!(Link::Airport.accept(&a, &b), Ok(()));
        assert_eq!(Link::Airport.accept(&a, &a), Err(Error::Destination));
        b.has_carry = 0;
        assert_eq!(Link::Airport.accept(&a, &b), Err(Error::Destination));
        b.has_carry = 1;
        b.progress[MISSION] = 7;
        assert_eq!(Link::Airport.accept(&a, &b), Err(Error::Destination));
        a.has_carry = 0;
        assert_eq!(a.change(true), Err(Error::Transfer));
    }

    #[test]
    fn a_retry_checks_the_source_before_consuming_a_path() {
        let mut r = record("M2c", 0);
        let test = |r: &Recording| r.restart(1, RETRY, true, true, true);
        assert_eq!(test(&r), Ok(Decision::Open(Link::Campaign)));
        assert_eq!(
            r.restart(1, RETRY, true, true, false),
            Err(Error::RetrySource)
        );
        assert_eq!(
            r.restart(1, RETRY, false, true, true),
            Err(Error::UnexpectedRetry)
        );
        assert_eq!(
            r.restart(0, RETRY, true, true, true),
            Ok(Decision::Continue)
        );
        assert_eq!(
            Link::Campaign.accept(&r, &record("M3a", 1)),
            Err(Error::Destination)
        );
        for slot in [1, 6, 8, 255] {
            r.progress[MISSION] = slot;
            assert_eq!(test(&r), Err(Error::RetrySource));
        }
        r.progress[MISSION] = 0;
        r.custom = 1;
        assert_eq!(test(&r), Err(Error::RetrySource));
        r.has_carry = 0;
        assert_eq!(
            r.restart(1, RETRY, true, false, false),
            Ok(Decision::Stop(Link::Campaign))
        );
    }

    #[test]
    fn custom_rematch_requires_the_same_pilots_ballot_and_map_bytes() {
        let custom = || {
            let mut r = record("Mp", 0);
            r.custom = 1;
            r.progress[MODE] = ASSAULT;
            r.progress[PLAYERS] = 2;
            r.progress[crate::profile::progress::PA] = 4;
            r
        };
        let first = custom();
        let check = |next: &Recording| Link::Assault.accept(&first, next);
        let mut next = custom();
        assert_eq!(check(&next), Ok(()));
        next.progress[PLAYERS] = 1;
        assert_eq!(check(&next), Err(Error::Destination));
        next.progress[PLAYERS] = 2;
        next.ballot = 1;
        assert_eq!(check(&next), Err(Error::Destination));
        next.ballot = 0;
        next.sha[0] = b'f';
        assert_eq!(check(&next), Err(Error::Destination));
    }

    #[test]
    fn linked_assault_rounds_can_change_level_but_keep_their_archive_and_build() {
        let mut a = record("Slim", 0);
        let mut b = record("Slim", 0);
        for r in [&mut a, &mut b] {
            r.progress[MODE] = ASSAULT;
            r.has_carry = 0
        }
        b.progress[13] = 9;
        assert_eq!(
            a.restart(0, RELOAD, true, true, false),
            Ok(Decision::Open(Link::Assault))
        );
        assert_eq!(Link::Assault.accept(&a, &b), Ok(()));
        b.exe[0] = 1;
        assert_eq!(Link::Assault.accept(&a, &b), Err(Error::DifferentBuild));
        b.exe[0] = 0;
        b.custom = 1;
        assert_eq!(Link::Assault.accept(&a, &b), Err(Error::Destination));
        b.custom = 0;
        b.sha[3] = b'e';
        assert_eq!(Link::Assault.accept(&a, &b), Err(Error::Destination));
    }
}
