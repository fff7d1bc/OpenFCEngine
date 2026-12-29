//! Per-launch installation settings, separate from the desktop profile.
#![forbid(unsafe_code)]
use crate::{
    actors::PLAYER_COUNT,
    menu,
    mission::loadout,
    observation::start::PROGRESS,
    profile::progress,
    records::Records,
    render::{
        RENDERER,
        display::FULL,
        software::{DESATURATE, REQUEST},
    },
    startup::DEBUG_TEXT,
};
use core::ffi::CStr;
pub mod bindings;
#[cfg(test)]
mod tests;

const DEFAULT_NAME: u32 = 0x4875bc;
const PERSON: u32 = 0x511de0;
const PROCESSOR: u32 = 0x48ce0e;
const SCRATCH: u32 = 0x499760;
const CAPACITY: usize = 264;

#[derive(Clone, Copy)]
#[repr(C)]
pub struct Preferences {
    pub resolution: u32,
    pub software: u32,
    pub coloring_off: u8,
    pub fullscreen: u8,
    pub debug_text: u8,
    pub processor: u8,
    pub player: [u8; 16],
}

pub struct Settings {
    pub levels: [u8; 3],
    pub preferences: Preferences,
    pub saved: bool,
    pub recovering: bool,
}

impl Settings {
    pub const fn new() -> Self {
        Self {
            levels: [63; 3],
            preferences: Preferences {
                resolution: 4,
                software: 0,
                coloring_off: 0,
                fullscreen: 0,
                debug_text: 0,
                processor: 0,
                player: [0; 16],
            },
            saved: false,
            recovering: false,
        }
    }

    pub fn load(&self, r: Records<'_>) {
        let p = self.preferences;
        if self.saved {
            r.write_bytes(PERSON, &p.player);
        } else {
            // The translated default name occupies only nine bytes including NUL.
            r.copy(DEFAULT_NAME, PERSON, 9);
        }
        r.set_u8(DESATURATE, p.coloring_off);
        r.set_u32(RENDERER, u32::from(p.software as u8));
        r.set_u32(REQUEST, p.resolution);
        r.set_u8(FULL, p.fullscreen);
        r.set_u8(DEBUG_TEXT, p.debug_text);
        r.set_u8(PROCESSOR, p.processor);
    }

    pub fn save(&mut self, r: Records<'_>) {
        let mut player = [0; 16];
        r.read_bytes(PERSON, &mut player);
        self.preferences = Preferences {
            resolution: r.u32(REQUEST),
            software: r.u32(RENDERER),
            coloring_off: r.u8(DESATURATE),
            fullscreen: r.u8(FULL),
            debug_text: r.u8(DEBUG_TEXT),
            processor: r.u8(PROCESSOR),
            player,
        };
        self.saved = true;
    }
}

/// Reset only progress and equipment. Reserved bytes and desktop preferences
/// survive starting a new game. Audio restoration happens once at launch.
pub fn reset_progress(r: Records<'_>, audio: Option<[u8; 3]>, apply: impl FnOnce([u8; 3])) {
    r.set_u8(menu::MODE, 1);
    r.set_u8(PROGRESS + progress::PA as u32, 1);
    r.set_u8(PROGRESS + progress::MISSION as u32, 0);
    r.set_u8(PROGRESS + progress::UNLOCKED as u32, 0);
    r.clear(PROGRESS + 4, progress::PLAYERS - 4);
    r.set_u32(PLAYER_COUNT, 1);
    r.set_u8(PROGRESS + progress::PLAYERS as u32, 1);
    for player in 0..2 {
        r.set_u8(
            PROGRESS + progress::OPTION as u32 + player,
            loadout::NORMAL as u8,
        );
        for (group, gun) in loadout::defaults().into_iter().enumerate() {
            r.set_u8(
                PROGRESS + progress::weapon_index(player as usize, group) as u32,
                gun,
            );
        }
    }
    r.set_u8(PROGRESS + progress::COMPLETE as u32, 0);
    r.set_u32(menu::ACTION, 0);
    if let Some(levels) = audio {
        r.write_bytes(menu::SAVE_EFFECTS, &levels);
        apply(levels);
        r.set_u8(PROGRESS + 40, r.u8(DESATURATE));
    }
}

#[derive(Clone, Copy)]
pub enum Directory {
    Game,
    Missions,
    Movies,
    MediaMissions,
    MediaVideo,
}

impl Directory {
    fn prefix(self) -> &'static [u8] {
        // Both roots include the separator appended after the drive or dot.
        match self {
            Self::Game => br"C:\\",
            Self::Missions => br"C:\\Missions\",
            Self::Movies => br"C:\\Movies\",
            Self::MediaMissions => br".\\FCopLAPD\Missions\",
            Self::MediaVideo => br".\\Video\",
        }
    }

    /// The caller can safely reuse its previous output as the next name by
    /// borrowing it only until the new path has been composed.
    pub fn path<'a>(self, name: &CStr, buffer: &'a mut [u8]) -> Option<&'a CStr> {
        let base = self.prefix();
        let file = name.to_bytes_with_nul();
        let dest = buffer.get_mut(..base.len() + file.len())?;
        dest[..base.len()].copy_from_slice(base);
        dest[base.len()..].copy_from_slice(file);
        CStr::from_bytes_with_nul(dest).ok()
    }

    pub fn data(self, r: Records<'_>, name: u32) -> u32 {
        // Bitmap and mission readers consume the same buffer. Compose first
        // in case name itself points there. Clear a stale path on failure.
        let mut bytes = [0; CAPACITY];
        let base = self.prefix();
        bytes[..base.len()].copy_from_slice(base);
        for i in base.len()..CAPACITY {
            let b = if name == 0 {
                0
            } else {
                r.u8(name + (i - base.len()) as u32)
            };
            bytes[i] = b;
            if b == 0 {
                r.write_bytes(SCRATCH, &bytes[..=i]);
                return SCRATCH;
            }
        }
        r.set_u8(SCRATCH, 0);
        SCRATCH
    }
}
