//! Original bitmap menu. A callback can change the active page, visit or
//! display. Hold only the record directory across it and reread the local
//! pointer at the same boundaries as the PC menu.
#![forbid(unsafe_code)]

mod buttons;
pub mod clock;
pub(crate) mod command;
mod draw;
mod mission;
mod selection;
#[cfg(test)]
mod tests;

use crate::{
    actors::{PLAYER_COUNT, SESSION},
    input::window::MENU_ACTIVE,
    mainmenu::layout,
    mission::{
        level::ROLE,
        loadout::VISIT_OPTIONS,
        phase::{self, PHASE},
    },
    observation::start::PROGRESS,
    profile::progress,
    records::Records,
    render::{self, display},
};
pub use mission::Briefing;

/// Detach the picture before releasing it. A redraw or a second cleanup
/// during the same return to setup must no longer see that allocation.
pub(crate) fn take_loading_card(r: Records<'_>) -> Option<u32> {
    let image = r.u32(crate::mainmenu::CARD);
    if image == 0 {
        return None;
    }
    r.set_u32(crate::mainmenu::CARD, 0);
    Some(image)
}

pub const SAVE_EFFECTS: u32 = PROGRESS + 37;
pub const SAVE_MUSIC: u32 = SAVE_EFFECTS + 1;
pub(crate) const RESTORE: u32 = 0x512064;
pub(crate) const RUNNING: u32 = 0x486248;
pub const ACTION: u32 = 0x499aa8;
pub(super) const MODE: u32 = PROGRESS + progress::MODE as u32;
const UNLOCKED: u32 = PROGRESS + progress::UNLOCKED as u32;
const REWARDS: u32 = PROGRESS + 4;
const RANK: u32 = PROGRESS + progress::RANK as u32;
const SELECTED: u32 = PROGRESS + progress::LEVEL as u32;
const OPTIONS: u32 = PROGRESS + progress::OPTION as u32;
pub(crate) const PLAYERS: u32 = PROGRESS + progress::PLAYERS as u32;
const COMPLETE: u32 = PROGRESS + progress::COMPLETE as u32;

pub(crate) const VISIT_PLAYERS: u32 = 12;
pub(crate) const VISIT_LEVEL: u32 = 76;
pub(crate) const VISIT_REWARDS: u32 = 140;

pub(crate) const ROW_BYTES: u32 = 20;
pub(crate) const COUNT: u32 = 12;
const CHOICE: u32 = 14;
pub(crate) const FLAGS: u32 = 16;
const DIRTY: u32 = 1;
const HIDDEN: u32 = 4;
pub(crate) const BUTTON_ROW: u32 = 8;
pub(crate) const STATE: u32 = BUTTON_ROW + FLAGS;
pub(crate) const BACKING: u32 = 28;
pub(crate) const COMMAND: u32 = 32;
const DOWN: u32 = 1;
const HOVER: u32 = 2;
const DISABLED: u32 = 4;
const INVISIBLE: u32 = 8;
pub(crate) const LEVEL: u32 = 0x488800;
const PENDING: u32 = 0x499ab0;
const CHANGED: u32 = 0x499ab8;
pub(crate) const LAST_DIFFICULTY: i8 = 9;

/// Requests whose UI or media owner may replace the page before returning.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Request {
    Reset,
    Network(bool),
    Settings,
    Help,
    Movie(u32),
    Outro(u32),
}

pub trait Front {
    fn image(&self, r: Records<'_>, index: u32) -> u32;
    fn draw(&self, r: Records<'_>, image: u32, xy: [i32; 2]);
    fn return_to_menu(&self);
    fn sound(&self, sample: u32);
    fn blocked(&self, button: u32) -> bool;
    fn confirm(&self, r: Records<'_>, quit: bool) -> bool;
    fn slots(&self, r: Records<'_>, load: bool) -> bool;
    fn custom_cycle(&self, r: Records<'_>) -> bool;
    fn open(&self, r: Records<'_>, request: Request);
}

pub struct Menu<'a, H> {
    r: Records<'a>,
    host: &'a H,
}

impl<'a, H> Menu<'a, H> {
    pub fn new(r: Records<'a>, host: &'a H) -> Self {
        Self { r, host }
    }
    fn session(&self) -> u32 {
        self.r.u32(SESSION)
    }
    fn page(&self) -> u32 {
        self.r.u32(layout::PAGE_LAYOUT)
    }
    fn dirty(&self) {
        self.set(self.page() + 16, DIRTY, true);
    }
    fn set(&self, address: u32, mask: u32, enabled: bool) {
        let old = self.r.u32(address);
        self.r
            .set_u32(address, if enabled { old | mask } else { old & !mask });
    }
    fn choice(&self, row: u32) -> i16 {
        self.r.u16(row + CHOICE) as i16
    }
    fn campaign(&self) -> bool {
        self.r.u8(MODE) != 0
    }
    fn map(&self, campaign: bool) -> u32 {
        map_row(campaign, self.r.u8(slot(campaign)) as i8 as u32)
    }
    fn assault_slot(&self) -> u32 {
        self.r.u8(slot(false)) as i8 as u32
    }
    fn buttons(&self, panel: u32) -> impl Iterator<Item = u32> + '_ {
        // Drawing one button can change the table or shorten its count.
        (0..).map_while(move |i: i32| {
            (i < self.r.u32(panel + 16) as i32)
                .then(|| self.r.u32(panel + 12) + layout::BUTTON * i as u32)
        })
    }
}

fn slot(campaign: bool) -> u32 {
    PROGRESS
        + (if campaign {
            progress::MISSION
        } else {
            progress::PA
        }) as u32
}
fn count(campaign: bool) -> u32 {
    (if campaign {
        progress::CAMPAIGN.len()
    } else {
        progress::ASSAULT.len()
    }) as u32
}
pub(crate) fn map_row(campaign: bool, index: u32) -> u32 {
    let base: u32 = 0x488250;
    let offset = if campaign { count(false) } else { 0 };
    base.wrapping_add(24u32.wrapping_mul(offset.wrapping_add(index)))
}
pub(crate) fn titles(campaign: bool) -> u32 {
    if campaign { 0x488228 } else { 0x488200 }
}

fn icon(player: u32, group: u32) -> u32 {
    layout::loadout(player) + ROW_BYTES * group
}
