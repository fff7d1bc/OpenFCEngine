//! Two pilots share a visit. Their equipment is grouped by pilot in memory,
//! by weapon type in a save, and by display order in the menu.
//! A pilot's difficulty is separate from Sky Captain's level.
mod choices;
use super::phase::LOADOUT;
use crate::records::Records;
pub(crate) use choices::{EASY, HARD, MENU_ROWS, NORMAL, PROTECTED, REWARD_ROW, defaults};

pub(crate) const VISIT_OPTIONS: [u32; 2] = [8, 152];

/// Gameplay reads the full word. Every nonzero seat uses the second
/// setting. Signed guards and the arithmetic for each option belong to
/// the caller, including how it treats an unknown value.
pub(crate) fn difficulty(r: Records<'_>, session: u32, seat: u8) -> u32 {
    r.u32(session + VISIT_OPTIONS[usize::from(seat != 0)])
}

/// Live offsets for gun, heavy and special. Spawning reads the low byte,
/// while saving validates the full words before narrowing them.
pub(crate) const fn weapon(seat: u32, group: u32) -> u32 {
    LOADOUT + 12 * seat + 4 * group
}

pub(crate) fn weapons(r: Records<'_>, session: u32, seat: u32) -> [u32; 3] {
    [0, 1, 2].map(|group| r.u32(session + weapon(seat, group)))
}

pub(crate) const PA_SHELF: u32 = 0x487610;

pub(crate) const fn pa_slot(group: usize, row: usize) -> u32 {
    PA_SHELF + (5 * group + row) as u32
}

// A custom map or an unlocked developer profile can expose these two
// cards locally. The LAN picker is independent of the local shelf.
pub(crate) const FUSION: u32 = pa_slot(1, 3);
pub(crate) const PLASMA: u32 = pa_slot(2, 2);

pub(crate) fn stock_pa(group: usize, row: usize) -> bool {
    !matches!(pa_slot(group, row), FUSION | PLASMA)
}
