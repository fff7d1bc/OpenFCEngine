//! Precinct Assault shares these records with the mission scripts. Keep
//! addresses here and credit decisions at the event that caused them.
//! A script or even a write through an alias can change a later lookup.
#![forbid(unsafe_code)]
use crate::records::Records;

mod grants;
pub(super) use grants::Grants;
#[cfg(any(test, not(feature = "module-tests")))]
pub(crate) use grants::checkpoint;
#[cfg(all(not(test), not(feature = "module-tests")))]
pub(crate) use grants::clear;
pub(crate) use grants::{complete, grant, pending, prepare, queue};

/// Each account has adjacent words for the two sides. Purchases spend
/// the current balance. Captures add to both the balance and earnings.
#[derive(Clone, Copy)]
pub(crate) enum Account {
    Funds = 100,
    Earned = 124,
    Outposts = 132,
}

impl Account {
    pub(crate) const fn offset(self, side: u32) -> u32 {
        self as u32 + 4 * side
    }

    /// Pilot records store the side as a signed byte. Preserve that
    /// indexing even when a mission supplies a value outside 0 and 1.
    pub(crate) fn at(self, session: u32, side: i8) -> u32 {
        (session + self as u32).wrapping_add_signed(4 * i32::from(side))
    }
}

/// Reservations include paid units waiting for a spawn slot. Unlike
/// the account pairs, these words group both forces of one side together.
#[derive(Clone, Copy, PartialEq, Eq)]
pub(crate) enum Force {
    Ground,
    Air,
}

impl Force {
    const fn in_pair(self) -> u32 {
        match self {
            Self::Ground => 0,
            Self::Air => 4,
        }
    }

    pub(crate) const fn reserved(self, side: u32) -> u32 {
        108 + 8 * side + self.in_pair()
    }

    pub(crate) const fn home_queue(self) -> u32 {
        176 + self.in_pair()
    }

    pub(crate) const fn post_queue(self, post: u32) -> u32 {
        192 + 8 * post + self.in_pair()
    }
}

pub(crate) const POST_OWNERS: u32 = 160;
pub(crate) const POST_PRICE: u32 = 30;

/// Spawn templates use one-based categories. Only these four contribute
/// to the unit columns on the results screen.
#[derive(Clone, Copy)]
pub(crate) enum Unit {
    Tank = 0,
    Jet = 1,
    Dreadnought = 2,
    Fortress = 3,
}

impl Unit {
    pub(crate) fn from_template(kind: u8) -> Option<Self> {
        match kind {
            1 => Some(Self::Tank),
            2 => Some(Self::Jet),
            3 => Some(Self::Dreadnought),
            4 => Some(Self::Fortress),
            _ => None,
        }
    }
}

#[derive(Clone, Copy)]
pub(crate) enum Counter {
    Released(Unit),
    Created(Unit),
    TurretsLost,
    TurretsClaimed,
    Kills,
    Deaths,
}

impl Counter {
    /// The results script reads the same twelve halfwords in column
    /// order. A unit pair stores losses first, the pilot pair kills first.
    fn index(self) -> u32 {
        match self {
            Self::Released(unit) => 2 * unit as u32,
            Self::Created(unit) => 2 * unit as u32 + 1,
            Self::TurretsLost => 8,
            Self::TurretsClaimed => 9,
            Self::Kills => 10,
            Self::Deaths => 11,
        }
    }
}

/// A pilot starts with the same counters and two timestamps as the
/// captain. Only a pilot has the two extra clocks for time in each form.
/// Resolve the owner again after callbacks or writes to shared links.
#[derive(Clone, Copy)]
pub(crate) struct Scorecard(u32);

impl Scorecard {
    pub(crate) const CAPTAIN_OFFSET: u32 = 40;
    pub(crate) fn pilot(block: u32) -> Self {
        Self(block)
    }

    pub(crate) fn captain(state: u32) -> Self {
        Self(state + Self::CAPTAIN_OFFSET)
    }

    pub(crate) fn increment(self, r: Records<'_>, counter: Counter) {
        let key = self.0 + 2 * counter.index();
        r.set_u16(key, r.u16(key).wrapping_add(1));
    }

    pub(crate) fn count(self, r: Records<'_>, counter: Counter) -> u16 {
        self.column(r, counter.index())
    }

    pub(crate) fn column(self, r: Records<'_>, index: u32) -> u16 {
        r.u16(self.0 + 2 * index)
    }

    pub(crate) fn first_death(self) -> u32 {
        self.0 + 32
    }

    pub(crate) fn first_outpost(self) -> u32 {
        self.0 + 36
    }

    pub(crate) fn form_clock(pilot: u32, form: i8) -> u32 {
        (pilot + 40).wrapping_add_signed(4 * i32::from(form))
    }
}
