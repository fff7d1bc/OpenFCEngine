//! Both campaigns and both local players share a 68-byte progress record.
//! Only values used as indices or selectors participate in admission.
use super::{Error, Result};
use crate::mission::loadout::{MENU_ROWS, PROTECTED};
#[cfg(any(test, feature = "module-tests"))]
use core::fmt::{self, Write};

pub const BYTES: usize = 68;
pub type Progress = [u8; BYTES];
pub const CAMPAIGN: [&str; 8] = ["M2c", "M3a", "M3b", "Ov", "M1a1", "Un", "Lax1", "M4a1"];
// Slot captions retain the spelling used by existing saves.
pub(crate) const ASSAULT: [&str; 6] = ["Slim", "ConFt", "hk", "Ovmp", "Mp", "Joke"];
pub(crate) const CUSTOM: usize = 4;
// Both airport recordings belong to one Crime War save slot.
pub(crate) const AIRPORT: u8 = 6;
const _: () = assert!((AIRPORT as usize) < CAMPAIGN.len());
pub(crate) const PA: usize = 0;
pub(crate) const MISSION: usize = 1;
pub(crate) const UNLOCKED: usize = 2;
pub(crate) const MODE: usize = 3;
pub(crate) const RANK: usize = 7;
pub(crate) const LEVEL: usize = 13;
pub(crate) const PLAYERS: usize = 19;
pub(crate) const OPTION: usize = 20;
pub(crate) const GUN: usize = 22;
pub(crate) const COMPLETE: usize = 36;

pub struct Selection {
    pub mode: u32,
    pub slot: u32,
    pub level: u32,
    pub players: u32,
}

/// Read the active map from a validated combined save.
pub fn selection(p: &Progress) -> Selection {
    let (slot, level) = if p[MODE] == 0 {
        (p[PA], p[LEVEL + p[PA] as usize] + 1)
    } else {
        (p[MISSION], 0)
    };
    Selection {
        mode: p[MODE].into(),
        slot: slot.into(),
        level: level.into(),
        players: p[PLAYERS].into(),
    }
}

/// A picker recording uses the Mp slot and captures either one or both pilots.
/// Ordinary saves still use the progress from before entering Custom.
pub fn custom_source(p: &Progress, name: &str) -> bool {
    matches!(p[PLAYERS], 1 | 2)
        && p[MODE] == 0
        && p[PA] as usize == CUSTOM
        && name == ASSAULT[CUSTOM]
}

/// Saves and replay headers store both guns, both heavies, then both specials.
pub(crate) const fn weapon_index(seat: usize, group: usize) -> usize {
    GUN + 2 * group + seat
}

pub(crate) fn weapons(save: &Progress, seat: usize) -> [u8; 3] {
    [0, 1, 2].map(|group| save[weapon_index(seat, group)])
}

fn valid_loadout(weapons: [u32; 3]) -> bool {
    // All authored weapons are admissible, including locally hidden rows.
    MENU_ROWS
        .iter()
        .zip(weapons)
        .all(|(group, id)| group.contains(&id))
}

/// Ignore an uninitialized slot, including an inactive second player.
/// Validate the full session words before narrowing to the save bytes.
pub fn capture(save: &mut Progress, players: u32, loadouts: Option<[[u32; 3]; 2]>) {
    if matches!(players, 1..=2) {
        save[PLAYERS] = players as u8;
    }
    let Some(gear) = loadouts else { return };
    for (i, loadout) in gear.into_iter().enumerate() {
        if valid_loadout(loadout) {
            for (group, id) in loadout.into_iter().enumerate() {
                save[weapon_index(i, group)] = id as u8;
            }
        }
    }
}

pub fn supported(p: &Progress) -> bool {
    (p[PA] as usize) < ASSAULT.len()
        && (p[MISSION] as usize) < CAMPAIGN.len()
        && (p[UNLOCKED] as usize) <= CAMPAIGN.len()
        && p[MODE] <= 1
        && matches!(p[PLAYERS], 1..=2)
        && p[COMPLETE] <= 1
        && (0..ASSAULT.len()).all(|i| p[RANK + i] <= 10 && p[LEVEL + i] < 10)
        && (0..2).all(|i| {
            p[OPTION + i] <= PROTECTED as u8 && valid_loadout(weapons(p, i).map(u32::from))
        })
}

#[derive(Clone, Copy)]
pub struct Slot(u32);
impl Slot {
    pub fn new(number: u32) -> Result<Self> {
        match number {
            1..=20 => Ok(Self(number)),
            _ => Err(Error::Invalid),
        }
    }
    pub fn number(self) -> u32 {
        self.0
    }
    pub fn file(self) -> [u8; 12] {
        let mut name = *b"slot-00.fcp\0";
        name[5] += (self.0 / 10) as u8;
        name[6] += (self.0 % 10) as u8;
        name
    }
    #[cfg(any(test, feature = "module-tests"))]
    pub fn caption(self, p: &Progress, utc: &str, out: &mut impl Write) -> fmt::Result {
        write!(out, "Slot {:02} | ", self.0)?;
        if p[MODE] != 0 {
            write!(out, "Campaign {}", CAMPAIGN[p[MISSION] as usize])?;
        } else {
            let slot = p[PA] as usize;
            write!(out, "PA {} L{}", ASSAULT[slot], 1 + p[LEVEL + slot])?;
        }
        write!(out, " | {utc}")
    }
}
