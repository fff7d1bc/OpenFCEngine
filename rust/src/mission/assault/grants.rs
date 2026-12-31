//! Developer Tools can be opened before a PA script sets the opening
//! balance. Hold only grants that the script would overwrite. The map
//! still chooses both its starting funds and when they become available.
use super::Account;
use crate::{
    actors::{SESSION, SESSION_MODE},
    menu::VISIT_PLAYERS,
    mission::phase::ASSAULT,
    records::Records,
    schedule::opening::{self, Opening},
};

pub(in crate::mission) struct Grants {
    opening: Option<Opening>,
    amounts: [u32; 2],
}

impl Grants {
    pub(in crate::mission) const EMPTY: Self = Self {
        opening: None,
        amounts: [0; 2],
    };
}

fn with<T>(r: Records<'_>, f: impl FnOnce(&mut Grants) -> T) -> T {
    r.players().0.grants.try_with(f).expect("nested PA grants")
}

pub(crate) fn prepare(r: Records<'_>) {
    let opening = if r.u32(r.u32(SESSION) + SESSION_MODE) == ASSAULT {
        opening::find(r)
    } else {
        None
    };
    with(r, |g| {
        *g = Grants {
            opening,
            ..Grants::EMPTY
        }
    });
}

#[cfg(all(not(test), not(feature = "module-tests")))]
pub(crate) fn clear(r: Records<'_>) {
    with(r, |g| *g = Grants::EMPTY);
}

#[cfg(any(test, not(feature = "module-tests")))]
pub(crate) fn checkpoint(r: Records<'_>) -> [u32; 3] {
    with(r, |g| {
        [
            g.opening.map_or(0, |o| o.index + 1),
            g.amounts[0],
            g.amounts[1],
        ]
    })
}

const GRANT: u32 = 100;
const LIMIT: u32 = 9999;

/// Sky Captain's account is untouched by the one-player deposit.
pub(crate) fn pending(r: Records<'_>, side: u32) -> bool {
    with(r, |g| g.opening.is_some())
        && (side == 0 || (side == 1 && r.u32(r.u32(SESSION) + VISIT_PLAYERS) == 2))
}

pub(crate) fn queue(r: Records<'_>, side: u32) -> Option<u32> {
    if !pending(r, side) {
        return None;
    }
    with(r, |g| {
        let total = g.amounts.get_mut(side as usize)?;
        if *total >= LIMIT {
            return None;
        }
        *total = (*total + GRANT).min(LIMIT);
        Some(*total)
    })
}

fn deliver(r: Records<'_>, side: u32, amount: u32) -> Option<(u32, u32)> {
    let key = r.u32(SESSION) + Account::Funds.offset(side);
    let before = r.u32(key);
    // Negative balances compare above the developer cap unsigned.
    if before >= LIMIT {
        return None;
    }
    let after = (before + amount).min(LIMIT);
    r.set_u32(key, after);
    Some((before, after))
}

pub(crate) fn grant(r: Records<'_>, side: u32) -> Option<(u32, u32)> {
    deliver(r, side, GRANT)
}

/// Only the completed action can consume the pending grants. A condition,
/// a different action or a later reactivation of the same row cannot.
pub(crate) fn complete(r: Records<'_>, row: u32, action: u32) {
    let Some(grants) = with(r, |g| {
        let opening = g.opening?;
        if (row, action) != (opening.row, opening.action) {
            return None;
        }
        g.opening = None;
        Some(core::mem::take(&mut g.amounts))
    }) else {
        return;
    };
    for (side, amount) in grants.into_iter().enumerate() {
        let side = side as u32;
        if amount != 0 {
            deliver(r, side, amount);
        }
    }
}
