//! Precinct Assault shares these records with the mission scripts. Keep
//! addresses here and credit decisions at the event that caused them.
//! A script or even a write through an alias can change a later lookup.
#![forbid(unsafe_code)]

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
    pub(crate) const fn in_pair(self) -> u32 {
        match self {
            Self::Ground => 0,
            Self::Air => 4,
        }
    }

    pub(crate) const fn reserved(self, side: u32) -> u32 {
        108 + 8 * side + self.in_pair()
    }
}

pub(crate) const POST_OWNERS: u32 = 160;
