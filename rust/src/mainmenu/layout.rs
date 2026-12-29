//! The numbered buttons mirror the original callback tables. Keyboard
//! order is deliberately independent of those IDs.
use super::{CARD, MENU_ACTIVE, PHASE, Point, Records, Scene};
use crate::{observation::start::PROGRESS, profile::progress, render::bitmap};

pub const START: usize = 0;
pub const MAP: usize = 1;
pub const MODE: usize = 2;
pub const NEW: usize = 3;
pub const LOAD: usize = 4;
pub const QUIT: usize = 8;
pub const LEVEL_DOWN: usize = 9;
pub const LEVEL_UP: usize = 10;
pub const BRIEFING: usize = 11;
pub const REPLAYS: usize = 12;
pub const NETWORK: usize = 13;
pub const MOVIE: usize = 14;
pub const MAP_FIRST: usize = 15;
pub const EQUIPMENT: usize = MAP_FIRST + progress::CAMPAIGN.len();
pub const GEAR: usize = 8;
pub const WEAPON_ARROWS: usize = 6;
pub const REFRESH: usize = EQUIPMENT + GEAR * 2;
pub const PREV: usize = REFRESH + 1;
pub const NEXT: usize = PREV + 1;
pub const ROW: usize = NEXT + 1;
pub const PAGE: usize = 7;
pub const ACTIONS: usize = ROW + PAGE;

pub(crate) const ATLAS: u32 = 0x499aa4;
pub(crate) const PATH: u32 = 0x4cdb00;
pub(crate) const MAIN: u32 = 0x4877a8;
pub(crate) const GEAR_BUTTONS: u32 = 0x487e88;
pub(crate) const CAMPAIGN: u32 = 0x4884a0;
pub(crate) const ASSAULT: u32 = 0x488630;
pub(crate) const fn loadout(player: u32) -> u32 {
    0x487c48 + 224 * player
}
pub(crate) const LEVELS: u32 = 0x488848;
pub(crate) const BUTTON: u32 = 44;
pub(crate) const PAGE_LAYOUT: u32 = PROGRESS + progress::BYTES as u32;
pub(crate) const CW_SOLO: u32 = 0x4888c8;
pub(crate) const CW_TWO: u32 = CW_SOLO + 24;
pub(crate) const PA_SOLO: u32 = CW_TWO + 24;
pub(crate) const PA_TWO: u32 = PA_SOLO + 24;

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Use {
    Input,
    ReplayQuit,
    Backdrop,
}

#[derive(Clone, Copy, Default, PartialEq, Eq, Debug)]
pub struct Rect {
    pub x: i32,
    pub y: i32,
    pub width: i32,
    pub height: i32,
}

impl Rect {
    pub fn contains(self, point: Point) -> bool {
        self.width > 0
            && self.height > 0
            && (point.x.wrapping_sub(self.x) as u32) < self.width as u32
            && (point.y.wrapping_sub(self.y) as u32) < self.height as u32
    }
}

#[derive(Clone, Copy, Default)]
pub struct Target {
    pub center: Point,
    pub hit: Rect,
    pub enabled: bool,
    pub visible: bool,
}

impl Target {
    fn local(x: i32, y: i32, width: i32, height: i32, enabled: bool) -> Self {
        Self {
            center: Point { x, y },
            hit: Rect {
                x: x.wrapping_sub(width / 2),
                y: y.wrapping_sub(height / 2),
                width,
                height,
            },
            enabled,
            visible: true,
        }
    }
    fn button(r: Records<'_>, key: u32, x: i32, y: i32, width: i32, height: i32) -> Self {
        let flags = r.u8(key + 24);
        Self {
            visible: flags & 8 == 0,
            ..Self::local(x, y, width, height, flags & 12 == 0)
        }
    }
}

pub struct Layout {
    pub campaign: bool,
    pub two: bool,
    pub sky: bool,
    pub custom: bool,
    pub map: usize,
    pub level: i32,
    pub maximum: i32,
    pub wrap: bool,
    pub panel: u32,
    pub markers: [u32; progress::CAMPAIGN.len()],
    pub buttons: [Target; ACTIONS],
}

pub fn picture(r: Records<'_>, id: u32) -> u32 {
    let list = r.u32(ATLAS);
    if list == 0 || id == 0 || id > r.u32(list) || r.u32(list + 4) == 0 {
        return 0;
    }
    bitmap::at(r, list, id).unwrap_or_default()
}

impl Layout {
    pub(super) fn read(
        r: Records<'_>,
        scene: Scene,
        purpose: Use,
        first: usize,
        labels_unavailable: bool,
    ) -> Option<Self> {
        if r.u8(MENU_ACTIVE) == 0
            || scene.modal != (purpose == Use::Backdrop)
            || (scene.modal && r.u32(PHASE) != 0)
        {
            return None;
        }
        // A replay can finish with the result picture still loaded.
        // Only its driver may locate Quit behind the idle PA picture.
        let card = r.u32(CARD) != 0;
        if card && (purpose != Use::ReplayQuit || r.u32(PHASE) != 0 || r.u8(PATH) != 0) {
            return None;
        }
        let page = r.u32(PAGE_LAYOUT);
        let (campaign, two, sky) = match page {
            CW_SOLO => (true, false, false),
            CW_TWO => (true, true, false),
            PA_SOLO => (false, false, true),
            PA_TWO => (false, true, false),
            _ => return None,
        };
        if card && campaign {
            return None;
        }
        let (slot, count) = if campaign {
            (progress::MISSION, progress::CAMPAIGN.len())
        } else {
            (progress::PA, progress::ASSAULT.len())
        };
        let map = usize::from(r.u8(PROGRESS + slot as u32));
        if map >= count {
            return None;
        }
        let mut layout = Self {
            campaign,
            two,
            sky,
            map,
            custom: !campaign && scene.maps.active,
            level: 0,
            maximum: 0,
            wrap: false,
            panel: r.u32(page + 12),
            markers: [0; progress::CAMPAIGN.len()],
            buttons: [Target::default(); ACTIONS],
        };
        layout.primary(r, labels_unavailable);
        layout.districts(r, count);
        if layout.custom {
            layout.catalogue(first, scene.maps.count)
        }
        layout.equipment(r);
        Some(layout)
    }

    fn primary(&mut self, r: Records<'_>, labels_unavailable: bool) {
        let t = &mut self.buttons;
        for (index, slot, x, y, w, h) in [
            (START, 11, 484, 304, 126, 25),
            (MAP, 9, 506, 47, 80, 26),
            (MODE, 8, 506, 77, 80, 26),
            (NEW, 0, 157, 47, 170, 26),
            (LOAD, 1, 157, 77, 170, 26),
            (5, 2, 157, 107, 170, 26),
            (6, 5, 157, 244, 170, 26),
            (7, 6, 157, 274, 170, 26),
            (QUIT, 7, 157, 304, 170, 26),
        ] {
            t[index] = Target::button(r, MAIN + BUTTON * slot, x, y, w, h);
        }
        // Replays owns the former Host slot. The PC Join button opens
        // Network for both hosting and joining a LAN game.
        t[REPLAYS] = Target::button(r, MAIN + 3 * BUTTON, 157, 162, 170, 26);
        t[REPLAYS].enabled = t[REPLAYS].visible && !labels_unavailable;
        t[NETWORK] = Target::button(r, MAIN + 4 * BUTTON, 157, 192, 170, 26);
        if self.campaign {
            t[BRIEFING] = Target::button(r, MAIN + 10 * BUTTON, 339, 304, 126, 25)
        }
    }

    fn districts(&mut self, r: Records<'_>, count: usize) {
        let base = if self.campaign { CAMPAIGN } else { ASSAULT };
        for i in 0..count {
            let key = base + BUTTON * i as u32;
            let faces = r.u32(key + 16);
            let image = if faces == 0 {
                0
            } else {
                picture(r, r.u32(faces + 4))
            };
            self.markers[i] = image;
            let x = r.u32(key + 8) as i32;
            let y = r.u32(key + 12) as i32;
            // Each marker's interior point is unique even where adjacent
            // billboard rectangles overlap along the coast.
            let mut t = Target::button(r, key, x.wrapping_add(16), y.wrapping_add(18), 0, 0);
            if image != 0 {
                t.hit = Rect {
                    x,
                    y,
                    width: r.u32(image + bitmap::WIDTH) as i32,
                    height: r.u32(image + bitmap::HEIGHT) as i32,
                };
            }
            if self.campaign && (i as i8) > r.u8(PROGRESS + progress::UNLOCKED as u32) as i8 {
                t.enabled = false
            }
            self.buttons[MAP_FIRST + i] = t;
        }
        self.buttons[MOVIE] = Target::button(r, base + BUTTON * count as u32, 316, 117, 30, 30);
    }

    fn catalogue(&mut self, first: usize, count: usize) {
        let t = &mut self.buttons;
        t[MOVIE..EQUIPMENT].fill(Target::default());
        t[START].enabled &= count > 0;
        t[REFRESH] = Target::local(339, 304, 126, 25, true);
        t[PREV] = Target::local(316, 270, 30, 24, first > 0);
        t[NEXT] = Target::local(508, 270, 30, 24, first + PAGE < count);
        for i in 0..count.saturating_sub(first).min(PAGE) {
            t[ROW + i] = Target::local(412, 112 + 21 * i as i32, 220, 21, true);
        }
    }

    fn equipment(&mut self, r: Records<'_>) {
        for i in 0..if self.two { 2 * GEAR } else { GEAR } {
            let key = GEAR_BUTTONS + BUTTON * i as u32;
            let (dx, dy, w, h) = if i % GEAR < WEAPON_ARROWS {
                (9, 5, 24, 16)
            } else {
                (7, 11, 20, 24)
            };
            let x = r.u32(key + 8).wrapping_add(dx) as i32;
            let y = r.u32(key + 12).wrapping_add(dy) as i32;
            self.buttons[EQUIPMENT + i] = Target::button(r, key, x, y, w, h);
        }
        if self.sky {
            self.level = i32::from(r.u8(PROGRESS + progress::LEVEL as u32 + self.map as u32)) + 1;
            let complete = i32::from(r.u8(PROGRESS + progress::RANK as u32 + self.map as u32));
            self.maximum = (complete + 1).min(10);
            self.wrap = complete == 10;
            self.buttons[LEVEL_DOWN] = Target::button(r, LEVELS + BUTTON, 335, 464, 29, 25);
            self.buttons[LEVEL_UP] = Target::button(r, LEVELS, 423, 464, 29, 25);
        }
    }
}
// Weapon arrows update the live icon and card together. A saved loadout
// may still describe the previous launch.
pub fn caption(r: Records<'_>, player: u32, row: usize) -> Option<&'static core::ffi::CStr> {
    if player >= 2 || !matches!(row, 0..=2 | 6) {
        return None;
    }
    let choice = r.u16(loadout(player) + row as u32 * 20 + 14);
    choice_caption(row, usize::from(choice))
}

/// A pending loadout can use the same captions before it owns the menu.
pub(crate) fn choice_caption(row: usize, choice: usize) -> Option<&'static core::ffi::CStr> {
    use core::ffi::CStr;
    const WEAPONS: [[&CStr; 5]; 3] = [
        [
            c"POWERED MINI-GUN",
            c"FLAMETHROWER",
            c"GATLING LASER",
            c"ELECTRIC GUN",
            c"RIOT SHIELD",
        ],
        [
            c"HELL FIRE 2000",
            c"CONCUSSION BEAM",
            c"HYPER VELOCITY ROCKET",
            c"FUSION TORPEDO",
            c"K-9 DRONE",
        ],
        [
            c"MORTAR LAUNCHER",
            c"POP-UP MINES",
            c"PLASMA FLARE",
            c"SHOCKWAVE GENERATOR",
            c"GRENADE LAUNCHER",
        ],
    ];
    const DIFFICULTY: [&CStr; 3] = [c"HARD", c"NORMAL", c"EASY"];
    if row == 6 {
        DIFFICULTY.get(choice).copied()
    } else {
        WEAPONS.get(row)?.get(choice).copied()
    }
}

pub use crate::render::output::menu_edge;
