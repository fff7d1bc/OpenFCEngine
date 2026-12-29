//! Two players share the campaign and map selection. Each loadout is
//! stored by slot in the profile and by player in the live mission.
use super::*;
use crate::mission::loadout::{self, MENU_ROWS, REWARD_ROW, weapon};

const MODE_ROW: u32 = 0x4876c0;
const OTHER_MODE: u32 = 0x4879e0;
const PLAYERS_ROW: u32 = 0x4876d4;
const PLAYERS_VALUE: u32 = 0x48791e;
const VISIT_MODE: u32 = 92;

fn saved_weapon(player: u32, group: u32) -> u32 {
    PROGRESS + progress::weapon_index(player as usize, group as usize) as u32
}

impl<H: Front> Menu<'_, H> {
    fn layout(&self, redraw: bool) {
        // This redraw observes the old page, the final one the new page.
        self.hide_status(redraw);
        let page = match (self.campaign(), self.r.u32(PLAYER_COUNT) == 1) {
            (true, true) => layout::CW_SOLO,
            (true, false) => layout::CW_TWO,
            (false, true) => layout::PA_SOLO,
            (false, false) => layout::PA_TWO,
        };
        self.r.set_u32(layout::PAGE_LAYOUT, page);
        if redraw {
            self.redraw();
        }
    }

    pub(super) fn read_difficulty(&self, player: u32) {
        let choice = self.choice(icon(player, 6)) as i8;
        self.r.set_u8(OPTIONS + player, choice as u8);
        self.r.set_u32(
            self.session() + VISIT_OPTIONS[player as usize],
            choice as u32,
        );
    }

    pub fn defaults(&self) {
        let r = self.r;
        self.layout(false);
        for offset in VISIT_OPTIONS {
            r.set_u32(self.session() + offset, loadout::NORMAL);
        }
        for (player, offset) in VISIT_OPTIONS.into_iter().enumerate() {
            self.select(
                icon(player as u32, 6),
                r.u16(self.session() + offset) as i16,
            );
            // The PC caches player one's row for both players here.
            r.set_u8(
                OPTIONS + player as u32,
                r.u8(self.session() + VISIT_OPTIONS[0]),
            );
        }
        self.select(PLAYERS_ROW, i16::from(r.u32(PLAYER_COUNT) != 1));
        self.select(MODE_ROW, i16::from(r.u8(MODE) as i8));
        self.select_title(false);
        self.select_title(true);
        self.enable_controls();
    }

    pub fn commit_gear(&self, player: u32) {
        for (group, items) in (0u32..).zip(MENU_ROWS) {
            let Some(&id) = items.get(self.choice(icon(player, group)) as usize) else {
                continue;
            };
            self.r.set_u8(saved_weapon(player, group), id as u8);
            self.r.set_u32(self.session() + weapon(player, group), id);
        }
    }

    fn show_gear(&self) {
        for player in 0..2 {
            for (group, items) in (0u32..).zip(MENU_ROWS) {
                let id = self.r.u32(self.session() + weapon(player, group));
                let Some(choice) = items.iter().position(|&item| item == id) else {
                    continue;
                };
                self.select(icon(player, group), choice as i16);
                self.select(icon(player, group + 3), choice as i16);
            }
        }
    }

    fn change_gear(&self, player: u32, id: u32) {
        let r = self.r;
        if id < layout::WEAPON_ARROWS as u32 {
            let group = id % 3;
            let row = icon(player, group);
            let card = icon(player, group + 3);
            let shelf = if r.u8(MODE) == 1 {
                0x487620u32.wrapping_add_signed(15 * i32::from(r.u8(UNLOCKED) as i8))
            } else {
                loadout::PA_SHELF
            } + 5 * group;
            let old = self.choice(row);
            r.set_u8(PENDING + 3 * player + group, 1);
            // One circuit bounds an empty shelf. The fifth item additionally
            // requires the reward, even if the current level marks it usable.
            for _ in 0..5 {
                self.step(row, id < 3);
                let choice = self.choice(row);
                if choice == REWARD_ROW as i16 && r.u8(REWARDS + group) == 0 {
                    continue;
                }
                if (0..5).contains(&choice) && r.u8(shelf + choice as u32) != 0 {
                    break;
                }
            }
            let choice = self.choice(row);
            r.set_u8(CHANGED, (choice != old).into());
            r.set_u16(card + CHOICE, choice as u16);
            self.set(card + FLAGS, DIRTY, true);
            self.dirty();
        }
        if r.u8(CHANGED) != 0 {
            self.commit_gear(player);
            self.host.sound(162);
        } else {
            // A wrap to the same weapon leaves the icon pending.
            self.host.sound(160);
        }
    }

    fn change_mode(&self) {
        if !self.host.custom_cycle(self.r) {
            let campaign = !self.campaign();
            self.r.set_u8(MODE, campaign.into());
            self.r
                .set_u32(self.session() + VISIT_MODE, (!campaign).into());
            self.select(MODE_ROW, i16::from(campaign));
            self.select(OTHER_MODE, i16::from(campaign));
            self.select_title(campaign);
            for player in 0..2 {
                for (group, id) in (0..).zip(loadout::defaults()) {
                    self.r
                        .set_u32(self.session() + weapon(player, group), id.into());
                }
            }
            self.show_gear();
            self.layout(true);
        }
        self.host.sound(159);
    }

    fn select_level(&self, show: bool) {
        let level = self.r.u8(SELECTED.wrapping_add(self.assault_slot())) as i8;
        self.select(LEVEL, i16::from(level));
        self.select(LEVEL + ROW_BYTES, i16::from(level));
        if show {
            self.draw_row(LEVEL + ROW_BYTES);
            self.r.set_u32(self.session() + VISIT_LEVEL, level as u32);
        }
    }

    fn change_level(&self, forward: bool) {
        let slot = self.assault_slot();
        let choice = self.choice(LEVEL);
        if if forward {
            choice >= i16::from(self.r.u8(RANK.wrapping_add(slot)) as i8)
        } else {
            choice == 0
        } {
            return;
        }
        self.step(LEVEL, forward);
        self.step(LEVEL + ROW_BYTES, forward);
        let saved = SELECTED.wrapping_add(slot);
        self.r.set_u8(saved, self.choice(LEVEL) as u8);
        self.r
            .set_u32(self.session() + VISIT_LEVEL, self.r.u8(saved) as i8 as u32);
        self.host.sound(161);
    }

    pub(super) fn map_index(&self, campaign: bool, id: u32) -> u32 {
        (0..count(campaign))
            .find(|&i| self.r.u32(map_row(campaign, i)) == id)
            .unwrap_or(count(campaign))
    }

    fn choose_map(&self, id: u32) {
        let campaign = self.campaign();
        self.r
            .set_u8(slot(campaign), self.map_index(campaign, id) as u8);
        self.select_title(campaign);
        self.draw_row(titles(campaign));
        if !campaign && self.r.u32(PLAYER_COUNT) == 1 {
            self.select_level(true);
        }
        self.visibility();
        self.draw_row(titles(campaign) + ROW_BYTES);
        let panel = self.r.u32(self.page() + 12);
        self.draw_button(
            panel,
            self.r.u32(panel + 12) + layout::BUTTON * count(campaign),
        );
    }

    pub fn restore(&self) {
        let r = self.r;
        r.set_u32(self.session() + VISIT_MODE, (!self.campaign()).into());
        self.select(MODE_ROW, i16::from(r.u8(MODE) as i8));
        for campaign in [true, false] {
            self.highlight(campaign, r.u8(slot(campaign)) as i8 as u32);
        }
        let players = r.u8(PLAYERS) as i8 as u32;
        r.set_u32(PLAYER_COUNT, players);
        r.set_u32(self.session() + VISIT_PLAYERS, players);
        self.select(PLAYERS_ROW, players.wrapping_sub(1) as i16);

        // Restore reads player one twice. Launch reads each row separately.
        for player in 0..2 {
            r.set_u16(
                icon(player, 6) + CHOICE,
                r.u8(OPTIONS + player) as i8 as u16,
            );
            self.read_difficulty(0);
        }
        for group in 0..3 {
            r.set_u32(
                self.session() + VISIT_REWARDS + 4 * group,
                r.u8(REWARDS + group) as i8 as u32,
            );
            for player in 0..2 {
                r.set_u32(
                    self.session() + weapon(player, group),
                    r.u8(saved_weapon(player, group)) as i8 as u32,
                );
            }
        }
        self.show_gear();
        self.select_level(false);
        r.set_u8(render::software::DESATURATE, r.u8(PROGRESS + 40));
        self.layout(true);
    }

    pub fn restore_progress(&self) {
        self.r.set_u32(ROLE, u32::MAX);
        for group in 0..3 {
            self.r.set_u8(
                REWARDS + group,
                self.r.u8(self.session() + VISIT_REWARDS + 4 * group),
            );
        }
        let level = self.r.u32(self.session() + VISIT_LEVEL) as i16;
        self.select(LEVEL, level);
        self.select(LEVEL + ROW_BYTES, level);
        self.hide_status(true);
        self.enable_controls();
        self.restore();
        self.hide_status(false);
    }

    pub(super) fn activate(&self, action: u32, id: u32) {
        let r = self.r;
        match action {
            command::NEW if self.host.confirm(self.r, false) => {
                self.host.open(r, Request::Reset);
                self.restore();
            }
            command::LOAD if self.host.slots(self.r, true) => self.restore(),
            command::SAVE => {
                r.set_u8(PLAYERS, r.u8(PLAYER_COUNT));
                self.commit_gear(0);
                self.commit_gear(1);
                self.host.slots(self.r, false);
            }
            command::HOST | command::JOIN => {
                self.host.open(r, Request::Network(action == command::HOST))
            }
            command::SETTINGS => {
                self.host.open(r, Request::Settings);
                r.set_u32(PHASE, r.u32(0x4995f8));
                r.set_u32(ACTION, r.u32(PHASE));
            }
            command::HELP => self.host.open(r, Request::Help),
            command::QUIT if self.host.confirm(self.r, true) => r.set_u32(ACTION, phase::LEAVE),
            command::PLAYERS => {
                self.step(PLAYERS_ROW, true);
                r.set_u32(
                    PLAYER_COUNT,
                    (i32::from(self.choice(PLAYERS_ROW)) + 1) as u32,
                );
                r.set_u32(
                    self.session() + VISIT_PLAYERS,
                    r.u16(PLAYERS_VALUE) as i16 as u32,
                );
                self.layout(true);
                self.host.sound(154);
            }
            command::MODE => self.change_mode(),
            command::BRIEFING => self
                .host
                .open(r, Request::Movie(r.u32(self.map(self.campaign()) + 8))),
            command::START => {
                r.set_u32(ACTION, phase::PLAY);
                self.host.sound(157);
            }
            command::LEAVE => r.set_u32(ROLE, u32::MAX),
            command::GEAR_ONE | command::GEAR_TWO => {
                self.change_gear(action - command::GEAR_ONE, id)
            }
            command::DIFFICULTY_ONE | command::DIFFICULTY_TWO => {
                let player = action - command::DIFFICULTY_ONE;
                self.step(icon(player, 6), id != 6);
                self.read_difficulty(player);
                self.host.sound(156);
            }
            command::MAP => self.choose_map(id),
            command::OUTRO => self.host.open(r, Request::Outro(self.map(self.campaign()))),
            command::LEVEL => self.change_level(id == 0),
            _ => {}
        }
    }
}
