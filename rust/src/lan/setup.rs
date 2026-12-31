//! Precinct Assault borrows the local setup for a whole LAN match,
//! including automatic retries. Only the agreed choices belong to both seats.
use super::{Failure, Result};
use crate::{
    actors::{PLAYER_COUNT, SESSION, SESSION_MODE},
    frontend::Setup,
    input::keyboard::BUTTONS,
    maps::chooser::Digest,
    menu::{self, VISIT_LEVEL, VISIT_PLAYERS},
    mission::{
        loadout::{self, FUSION, MENU_ROWS, PLASMA, VISIT_OPTIONS},
        phase::{RESULT_A, RESULT_B},
    },
    observation::start::{self, PROGRESS},
    profile::progress::{self, Progress},
    records::Records,
    startup, stock,
};

#[cfg(test)]
mod tests;

/// Weapon IDs in gun, heavy, special order. Difficulty follows the three
/// menu rows (Hard, Normal, Easy). The fourth save value grants extra ammo.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Kit {
    pub weapons: [u8; 3],
    pub difficulty: u8,
}

impl Default for Kit {
    fn default() -> Self {
        Self {
            weapons: loadout::defaults(),
            difficulty: loadout::NORMAL as u8,
        }
    }
}

impl Kit {
    pub fn from_rows(rows: [u8; 3], difficulty: u8) -> Result<Self> {
        let mut weapons = [0; 3];
        for (i, row) in rows.into_iter().enumerate() {
            weapons[i] = *MENU_ROWS[i].get(usize::from(row)).ok_or(Failure::Invalid)? as u8;
        }
        let kit = Self {
            weapons,
            difficulty,
        };
        kit.valid().then_some(kit).ok_or(Failure::Invalid)
    }

    /// Both pilots can choose every menu weapon independently of local progress.
    pub fn rows(self) -> Result<[u8; 3]> {
        if self.difficulty > loadout::EASY as u8 {
            return Err(Failure::Invalid);
        }
        let mut rows = [0; 3];
        for (i, id) in self.weapons.into_iter().enumerate() {
            rows[i] = MENU_ROWS[i]
                .iter()
                .position(|&n| n == u32::from(id))
                .ok_or(Failure::Invalid)? as u8;
        }
        Ok(rows)
    }

    pub fn valid(self) -> bool {
        self.rows().is_ok()
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Settings {
    pub map: u8,
    pub custom: Option<Digest>,
    pub kits: [Kit; 2],
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            map: 1,
            custom: None,
            kits: [Kit::default(); 2],
        }
    }
}

pub(super) fn valid_digest(digest: Digest) -> bool {
    digest.0[64] == 0
        && digest.0[..64]
            .iter()
            .all(|b| matches!(b, b'0'..=b'9' | b'a'..=b'f'))
}

/// Archive admission always checks the local source, including on rematches.
/// A custom map can have the same bytes as stock Mp. Only a pinned selection
/// from the agreed custom folder counts as a custom launch.
pub(crate) fn accepts_archive(
    settings: Option<Settings>,
    name: &str,
    digest: &str,
    custom: bool,
    assisted: bool,
) -> bool {
    if assisted {
        return false;
    }
    if let Some(s) = settings {
        if !s.valid()
            || !stock::archive(false, s.map, false).is_some_and(|a| a.to_bytes() == name.as_bytes())
        {
            return false;
        }
        if let Some(key) = s.custom {
            return custom && key.0[..64] == *digest.as_bytes();
        }
    }
    !custom && stock::matches(name.as_bytes(), digest.as_bytes())
}

impl Settings {
    pub fn valid(self) -> bool {
        usize::from(self.map) < progress::ASSAULT.len()
            && self
                .custom
                .is_none_or(|key| usize::from(self.map) == progress::CUSTOM && valid_digest(key))
            && self.kits.into_iter().all(Kit::valid)
    }

    /// Validate the values actually installed by the ordinary PA start
    /// path, including any selection the menu reconstructed after a retry.
    pub fn installed(self, r: Records<'_>) -> bool {
        let s = r.u32(SESSION);
        s != 0
            // flow::reset has cleared the live actor count for loading.
            && r.u8(PROGRESS + progress::PLAYERS as u32) == 2
            && r.u32(s + VISIT_PLAYERS) == 2
            && r.u32(s + SESSION_MODE) == 1
            && r.u32(s + VISIT_LEVEL) == 0
            && r.u8(PROGRESS + progress::MODE as u32) == 0
            && r.u8(PROGRESS + progress::PA as u32) == self.map
            && self.kits.into_iter().enumerate().all(|(seat, kit)| {
                r.u32(s + VISIT_OPTIONS[seat]) == u32::from(kit.difficulty)
                    && kit.weapons.into_iter().enumerate().all(|(group, weapon)| {
                        r.u32(s + loadout::weapon(seat as u32, group as u32)) == u32::from(weapon)
                    })
            })
    }
}

// startup::allocate reserves 61 words. The numeric range from points to
// the event latch includes both teams' earnings, rewards and all carry.
// The four script references at the end are rebound by scripts::initialize.
const SESSION_BYTES: usize = 244;
const POINTS: u32 = crate::mission::assault::Account::Funds.offset(0);
const REFERENCES: u32 = 228;

#[must_use]
pub struct Draft {
    progress: Progress,
    local: Setup,
    shelf: [u8; 2],
    results: [u32; 2],
    level: u32,
    counters: [u8; (REFERENCES - POINTS) as usize],
}

/// Rebuild the startup fields, including the static name reference. Never
/// save or reinstate an address from a previous mission. The archive can
/// open before launch commits the gear, and menu restore reads option 0 twice.
fn install(r: Records<'_>, p: &Progress) {
    let s = r.u32(SESSION);
    // Drop the previous visit's published actions, including Escape.
    // Leave the devices alone so a held direction survives loading.
    r.clear(BUTTONS, 8);
    r.clear(s, SESSION_BYTES);
    startup::defaults(r);
    r.write_bytes(PROGRESS, p);
    let players = u32::from(p[progress::PLAYERS]);
    r.set_u32(PLAYER_COUNT, players);
    r.set_u32(s + VISIT_PLAYERS, players);
    r.set_u32(s + SESSION_MODE, u32::from(p[progress::MODE] == 0));
    for (seat, offset) in VISIT_OPTIONS.into_iter().enumerate() {
        r.set_u32(s + offset, u32::from(p[progress::OPTION + seat]));
        for (group, id) in (0..).zip(progress::weapons(p, seat)) {
            r.set_u32(s + loadout::weapon(seat as u32, group), u32::from(id));
        }
    }
}

impl Draft {
    /// Call once at setup, then rebuild the visible menu rows after releasing
    /// the UI borrow. Park the whole local setup so a Custom match can
    /// return to its own kit and still restore stock progress on exit.
    pub fn enter(r: Records<'_>, setup: &mut Setup, settings: Settings) -> Result<Self> {
        if !settings.valid() {
            return Err(Failure::Invalid);
        }
        let s = r.u32(SESSION);
        if s == 0 || !r.readable(s, SESSION_BYTES) {
            return Err(Failure::Unexpected);
        }
        // Changing mode can reset the visible equipment before a save.
        let mut p = start::snapshot(r, false);
        let mut counters = [0; (REFERENCES - POINTS) as usize];
        r.read_bytes(s + POINTS, &mut counters);
        let draft = Self {
            progress: p,
            local: core::mem::replace(setup, Setup::new()),
            shelf: [r.u8(FUSION), r.u8(PLASMA)],
            results: [RESULT_A, RESULT_B].map(|offset| r.u32(s + offset)),
            level: r.u32(s + VISIT_LEVEL),
            counters,
        };
        // The local audio and display fields follow the completion flag.
        p[..=progress::COMPLETE].fill(0);
        p[progress::PA] = settings.map;
        p[progress::OPTION..progress::OPTION + 2]
            .copy_from_slice(&settings.kits.map(|kit| kit.difficulty));
        let gear = settings.kits.map(|kit| kit.weapons.map(u32::from));
        progress::capture(&mut p, 2, Some(gear));
        install(r, &p);
        setup.select(r, false);
        Ok(draft)
    }

    /// Restore on cancellation or final return to setup. A retry still owns
    /// its live counters and must open the next archive with them intact.
    pub fn restore(mut self, r: Records<'_>, setup: &mut Setup) {
        for key in [menu::SAVE_EFFECTS, menu::SAVE_MUSIC] {
            self.progress[(key - PROGRESS) as usize] = r.u8(key);
        }
        install(r, &self.progress);
        let s = r.u32(SESSION);
        r.set_u32(s + VISIT_LEVEL, self.level);
        r.set_u32(s + RESULT_A, self.results[0]);
        r.set_u32(s + RESULT_B, self.results[1]);
        r.write_bytes(s + POINTS, &self.counters);
        r.set_u8(FUSION, self.shelf[0]);
        r.set_u8(PLASMA, self.shelf[1]);
        *setup = self.local;
    }
}
