//! Menu state which survives a redraw, a visit, or an automatic retry.
#![forbid(unsafe_code)]
use crate::{
    actors::SESSION,
    mainmenu::layout,
    menu::{self, VISIT_LEVEL, VISIT_REWARDS},
    mission::loadout::{FUSION, PLASMA, VISIT_OPTIONS},
    observation::start::{CARRY, PROGRESS},
    profile::progress::{self, Progress},
    records::Records,
};

pub mod controls;
pub mod display;
pub mod preferences;
pub(crate) mod results;
#[cfg(test)]
mod tests;

/// Keep the level or seat count visible even with a long UTF-8 map name.
pub(crate) fn custom_title(name: &str, level: Option<u32>) -> crate::panel::Text<56> {
    use crate::panel::Text;
    let limit = if level.is_some() { 22 } else { 32 };
    let short = &name[..name.floor_char_boundary(limit.min(name.len()))];
    match level {
        Some(n) => Text::new(format_args!("CUSTOM  {short}  SKY CAPTAIN LEVEL {n}")),
        None => Text::new(format_args!("CUSTOM  {short}  2 PLAYER")),
    }
}

/// Automated visits may quit, but may never replace the current progress.
pub fn accepted(quit: bool, automatic: bool, choose: impl FnOnce() -> bool) -> bool {
    if automatic { quit } else { choose() }
}

const REWARDS: core::ops::Range<usize> = 4..progress::RANK;
pub(crate) const SLOT: usize = progress::CUSTOM;
const LEVELS: u8 = menu::LAST_DIFFICULTY as u8 + 1;
const _: () = assert!(SLOT < progress::ASSAULT.len());

pub fn progress(r: Records<'_>) -> Progress {
    let mut p = [0; progress::BYTES];
    r.read_bytes(PROGRESS, &mut p);
    p
}

/// The developer setup includes the bonus map, unlike normal game completion.
pub fn unlock(p: &mut Progress) {
    use progress::*;
    if p[PA] as usize >= ASSAULT.len() {
        p[PA] = 0;
    }
    if p[MISSION] as usize >= CAMPAIGN.len() {
        p[MISSION] = 0;
    }
    p[UNLOCKED] = CAMPAIGN.len() as u8;
    p[REWARDS].fill(1);
    p[RANK..LEVEL].fill(LEVELS);
    for level in &mut p[LEVEL..PLAYERS] {
        if *level >= LEVELS {
            *level = 0;
        }
    }
    p[COMPLETE] = 1;
}

fn all_options(p: &Progress) -> bool {
    p[progress::UNLOCKED] as usize == progress::CAMPAIGN.len()
        && p[REWARDS].iter().all(|&x| x != 0)
        && p[progress::RANK..progress::LEVEL]
            .iter()
            .all(|&x| x == LEVELS)
}

fn prepare(p: &mut Progress, slot: usize) {
    p[progress::PA] = slot as u8;
    p[REWARDS].fill(1);
    p[progress::RANK + slot] = LEVELS;
    p[progress::LEVEL + slot] = 0;
}

pub fn blocked(button: u32, available: bool) -> bool {
    let movie = layout::ASSAULT + progress::ASSAULT.len() as u32 * layout::BUTTON;
    (layout::ASSAULT..=movie).contains(&button)
        || (button == layout::MAIN + 11 * layout::BUTTON && !available)
}

/// A win already raised the live Sky Captain level. Holding the selected
/// difficulty here skips stock progression and movies without changing the
/// result or reload request.
pub fn result(r: Records<'_>) -> Option<u32> {
    let session = r.u32(SESSION);
    if session == 0
        || r.u8(menu::MODE) != 0
        || r.u8(PROGRESS + progress::PA as u32) != SLOT as u8
        || r.u8(PROGRESS + progress::PLAYERS as u32) != 1
    {
        return None;
    }
    let level = u32::from(r.u8(PROGRESS + (progress::LEVEL + SLOT) as u32));
    r.set_u32(session + VISIT_LEVEL, level);
    Some(level + 1)
}

/// Custom borrows one PA slot, so an ordinary save needs the stock choices
/// from entry, even after playing several matches on a different map.
struct Draft {
    progress: Progress,
    fusion: u8,
    plasma: u8,
    carry: [u32; CARRY.len()],
    level: u32,
    second_option: u32,
    assisted: bool,
}

impl Draft {
    fn save(&self, r: Records<'_>) -> Progress {
        // Effects and music follow the user across every MAP choice.
        let mut p = self.progress;
        for key in [menu::SAVE_EFFECTS, menu::SAVE_MUSIC] {
            p[(key - PROGRESS) as usize] = r.u8(key);
        }
        p
    }
}

pub struct Setup {
    pub assisted: bool,
    draft: Option<Draft>,
}

impl Setup {
    pub const fn new() -> Self {
        Self {
            assisted: false,
            draft: None,
        }
    }

    pub fn select(&mut self, r: Records<'_>, developer: bool) {
        self.assisted = developer;
        let enable = u8::from(developer && all_options(&progress(r)));
        r.set_u8(FUSION, enable);
        r.set_u8(PLASMA, enable);
    }

    pub fn developer_store(&self) -> bool {
        self.draft.as_ref().map_or(self.assisted, |d| d.assisted)
    }

    pub fn original(&self, r: Records<'_>) -> Option<Progress> {
        self.draft.as_ref().map(|d| d.save(r))
    }

    pub fn capture(&mut self, r: Records<'_>, session: u32) {
        self.draft = Some(Draft {
            progress: progress(r),
            fusion: r.u8(FUSION),
            plasma: r.u8(PLASMA),
            carry: CARRY.map(|word| r.u32(session + 4 * word)),
            level: r.u32(session + VISIT_LEVEL),
            second_option: r.u32(session + VISIT_OPTIONS[1]),
            assisted: self.assisted,
        });
    }

    pub fn enter(&mut self, r: Records<'_>) {
        let mut p = progress(r);
        prepare(&mut p, SLOT);
        r.write_bytes(PROGRESS, &p);
        r.set_u8(PLASMA, 1);
        r.set_u8(FUSION, 1);
        self.assisted = false;
    }

    pub fn restore(&mut self, r: Records<'_>) -> bool {
        let Some(d) = self.draft.take() else {
            return false;
        };
        let session = r.u32(SESSION);
        let p = d.save(r);
        r.write_bytes(PROGRESS, &p);
        r.set_u8(FUSION, d.fusion);
        r.set_u8(PLASMA, d.plasma);
        self.assisted = d.assisted;
        for (word, value) in CARRY.into_iter().zip(d.carry) {
            r.set_u32(session + 4 * word, value);
        }
        r.set_u32(session + VISIT_LEVEL, d.level);
        r.set_u32(session + VISIT_OPTIONS[1], d.second_option);
        for (i, &reward) in p[REWARDS].iter().enumerate() {
            r.set_u32(session + VISIT_REWARDS + 4 * i as u32, u32::from(reward));
        }
        true
    }
}
