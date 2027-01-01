//! One process may play two visits. A restart is a replay of the same
//! mission. The airport transfer is the only supported change of archive.
//! Neither case loads a second save into the running game.
#![forbid(unsafe_code)]
use super::Recording;
use crate::{
    mission::phase::{RELOAD, RETRY},
    profile::progress::{AIRPORT, CAMPAIGN, MISSION, MODE, PLAYERS},
    stock,
};

const ASSAULT: u8 = 0;
const CRIME_WAR: u8 = 1;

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

impl Recording {
    fn archive_name(&self) -> &[u8] {
        self.archive.split(|&b| b == 0).next().unwrap_or_default()
    }

    fn airport_with_carry(&self) -> bool {
        self.progress[MODE] == CRIME_WAR && self.progress[MISSION] == AIRPORT && self.has_carry != 0
    }

    fn campaign_retry_source(&self) -> bool {
        let slot = self.progress[MISSION];
        let name = self.archive_name();
        self.custom == 0
            && self.has_carry != 0
            && slot != AIRPORT
            && CAMPAIGN.get(usize::from(slot)).map(|s| s.as_bytes()) == Some(name)
            && self.sha[64] == 0
            && stock::matches(name, &self.sha[..64])
    }

    /// A lone retry can end even for an older file with no carry words.
    /// Only a linked campaign retry requires the stock map and original slot.
    pub fn restart(
        &self,
        mode: u32,
        phase: u32,
        started: bool,
        has_next: bool,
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
        if !has_next {
            return Ok(Decision::Stop(link));
        }
        if link == Link::Campaign && !self.campaign_retry_source() {
            return Err(Error::RetrySource);
        }
        Ok(Decision::Open(link))
    }

    pub fn airport_transfer(&self, success: bool) -> Result<Decision, Error> {
        if self.archive_name() != b"Lax1" {
            return Ok(Decision::Continue);
        }
        if !success || !self.airport_with_carry() {
            return Err(Error::Transfer);
        }
        Ok(Decision::Open(Link::Airport))
    }
}

impl Link {
    /// Check identities here. Progress and carry words can change during
    /// the first visit. Start::header checks them against the running world
    /// when the next archive opens.
    pub fn accept(self, first: &Recording, next: &Recording) -> Result<(), Error> {
        if first.exe != next.exe {
            return Err(Error::DifferentBuild);
        }
        let same_map = || {
            first.archive == next.archive && first.sha == next.sha && first.custom == next.custom
        };
        let matched = match self {
            Self::Campaign => {
                same_map()
                    && next.progress[MODE] == CRIME_WAR
                    && next.progress[MISSION] == first.progress[MISSION]
                    && next.has_carry != 0
            }
            // A new PA round may promote Sky Captain to another difficulty.
            Self::Assault => {
                same_map()
                    && first.progress[MODE] == ASSAULT
                    && next.progress[MODE] == ASSAULT
                    && first.progress[PLAYERS] == next.progress[PLAYERS]
                    && first.ballot == next.ballot
            }
            Self::Airport => next.archive_name() == b"Lax2" && next.airport_with_carry(),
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
        r.sha
            .copy_from_slice(stock::digest(name.as_bytes()).unwrap().to_bytes_with_nul());
        r.progress[MODE] = CRIME_WAR;
        r.progress[MISSION] = slot;
        r.has_carry = 1;
        r
    }

    #[test]
    fn only_a_successful_first_visit_can_open_the_second_airport() {
        let mut a = record("Lax1", 6);
        let mut b = record("Lax2", 6);
        assert_eq!(a.airport_transfer(false), Err(Error::Transfer));
        assert_eq!(a.restart(1, RETRY, true, true), Err(Error::RetrySource));
        assert_eq!(a.airport_transfer(true), Ok(Decision::Open(Link::Airport)));
        assert_eq!(b.airport_transfer(true), Ok(Decision::Continue));
        assert_eq!(Link::Airport.accept(&a, &b), Ok(()));
        assert_eq!(Link::Airport.accept(&a, &a), Err(Error::Destination));
        b.has_carry = 0;
        assert_eq!(Link::Airport.accept(&a, &b), Err(Error::Destination));
        b.has_carry = 1;
        b.progress[MISSION] = 7;
        assert_eq!(Link::Airport.accept(&a, &b), Err(Error::Destination));
        a.has_carry = 0;
        assert_eq!(a.airport_transfer(true), Err(Error::Transfer));
    }

    #[test]
    fn a_retry_checks_the_source_before_consuming_a_path() {
        let mut r = record("M2c", 0);
        let test = |r: &Recording| r.restart(1, RETRY, true, true);
        assert_eq!(test(&r), Ok(Decision::Open(Link::Campaign)));
        r.sha[0] ^= 1;
        assert_eq!(test(&r), Err(Error::RetrySource));
        r.sha[0] ^= 1;
        assert_eq!(
            r.restart(1, RETRY, false, true),
            Err(Error::UnexpectedRetry)
        );
        assert_eq!(r.restart(0, RETRY, true, true), Ok(Decision::Continue));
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
            r.restart(1, RETRY, true, false),
            Ok(Decision::Stop(Link::Campaign))
        );
    }

    #[test]
    fn campaign_headers_require_carry_but_the_live_visit_checks_its_values() {
        let first = record("M2c", 0);
        let mut next = record("M2c", 0);
        next.carry[0] = 1;
        assert_eq!(Link::Campaign.accept(&first, &next), Ok(()));
        next.has_carry = 0;
        assert_eq!(
            Link::Campaign.accept(&first, &next),
            Err(Error::Destination)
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
        next.sha[0] ^= 1;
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
            a.restart(0, RELOAD, true, true),
            Ok(Decision::Open(Link::Assault))
        );
        assert_eq!(Link::Assault.accept(&a, &b), Ok(()));
        b.exe[0] = 1;
        assert_eq!(Link::Assault.accept(&a, &b), Err(Error::DifferentBuild));
        b.exe[0] = 0;
        b.custom = 1;
        assert_eq!(Link::Assault.accept(&a, &b), Err(Error::Destination));
        b.custom = 0;
        b.sha[3] ^= 1;
        assert_eq!(Link::Assault.accept(&a, &b), Err(Error::Destination));
    }
}
