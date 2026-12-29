//! Rows store signed choices. Button rows contain one image triplet per
//! choice. A missing hover or held image falls back to the normal face.
use super::*;
use crate::render::bitmap;

const ANIMATED: u32 = 2;
const REPAINT: u32 = 40;

fn buttons(campaign: bool) -> u32 {
    if campaign {
        layout::CAMPAIGN
    } else {
        layout::ASSAULT
    }
}

impl<H: Front> Menu<'_, H> {
    fn image(&self, row: u32, index: i32) -> u32 {
        let address = self.r.u32(row + 8).wrapping_add_signed(index * 4);
        self.host.image(self.r, self.r.u32(address))
    }

    fn mark(&self, row: u32) {
        if self.r.u32(row + FLAGS) & HIDDEN == 0 {
            self.set(row + FLAGS, DIRTY, true);
            self.dirty();
        }
    }

    fn row_image(&self, row: u32, choice: i16, mark: bool) -> u32 {
        if choice < 0 || choice >= self.r.u16(row + COUNT) as i16 {
            return 0;
        }
        let image = self.image(row, i32::from(choice));
        if image != 0 {
            self.r.set_u16(row + CHOICE, choice as u16);
        }
        // An empty slot still dirties a visible row.
        if mark {
            self.mark(row);
        }
        image
    }

    pub(super) fn select(&self, row: u32, choice: i16) {
        self.row_image(row, choice, true);
    }

    pub(super) fn step(&self, row: u32, forward: bool) {
        // Wrap at storage width before testing the requested bound only.
        let next = self.choice(row).wrapping_add(if forward { 1 } else { -1 });
        let count = self.r.u16(row + COUNT);
        let choice = match forward {
            true if next >= count as i16 => 0,
            false if next < 0 => count.wrapping_sub(1),
            _ => next as u16,
        };
        self.r.set_u16(row + CHOICE, choice);
        self.mark(row);
    }

    fn paint(&self, image: u32, at: u32) {
        if image != 0 {
            self.host.draw(
                self.r,
                image,
                [self.r.u32(at) as i32, self.r.u32(at + 4) as i32],
            );
        }
    }

    pub(super) fn draw_row(&self, row: u32) {
        if self.r.u8(row + FLAGS) & HIDDEN as u8 == 0 {
            self.paint(self.row_image(row, self.choice(row), false), row);
        }
    }

    fn face(&self, button: u32, index: i32) -> u32 {
        let row = button + BUTTON_ROW;
        self.image(row, 3 * i32::from(self.choice(row)) + index)
    }

    pub(super) fn button_size(&self, button: u32) -> Option<[u32; 2]> {
        let image = (0..3).map(|i| self.face(button, i)).find(|&n| n != 0)?;
        Some([
            self.r.u32(image + bitmap::WIDTH),
            self.r.u32(image + bitmap::HEIGHT),
        ])
    }

    pub(super) fn draw_button(&self, panel: u32, button: u32) {
        let flags = self.r.u32(button + STATE);
        if flags & INVISIBLE != 0 {
            return;
        }
        let face = match flags {
            f if f & DOWN != 0 => 1,
            f if f & HOVER != 0 => 2,
            _ => 0,
        };
        let mut image = self.face(button, face);
        if image == 0 && face != 0 {
            image = self.face(button, 0);
        }
        if image == 0 {
            return;
        }
        let backing = i32::from(self.r.u8(button + BACKING) as i8);
        if backing != 0 {
            let table = self.r.u32(panel + 28);
            if table != 0 {
                let graphic = self.r.u32(table.wrapping_add_signed(4 * (backing - 1)));
                self.paint(self.host.image(self.r, graphic), panel);
            }
        }
        self.paint(image, button + BUTTON_ROW);
    }

    fn show(&self, button: u32, visible: bool) {
        self.set(button + STATE, INVISIBLE, !visible);
        if visible {
            self.set(button + REPAINT, 1, true);
            self.dirty();
        }
    }

    pub(super) fn visibility(&self) {
        let r = self.r;
        let campaign = self.campaign();
        let unlocked = if campaign {
            (r.u8(slot(true)) as i8) < r.u8(UNLOCKED) as i8
        } else {
            (r.u8(RANK.wrapping_add(self.assault_slot())) as i8) > LAST_DIFFICULTY
        };
        let movie = buttons(campaign) + layout::BUTTON * count(campaign);
        self.show(movie, unlocked);
        if !campaign {
            self.set(
                movie - layout::BUTTON + STATE,
                DISABLED,
                r.u8(COMPLETE) == 0,
            );
        }
        self.show(layout::MAIN + 10 * layout::BUTTON, campaign);
        self.set(titles(campaign) + ROW_BYTES + FLAGS, HIDDEN, !unlocked);
    }

    pub(super) fn enable_controls(&self) {
        for i in 0..2 * layout::GEAR as u32 {
            self.set(
                layout::GEAR_BUTTONS + i * layout::BUTTON + STATE,
                DISABLED,
                false,
            );
        }
        self.set(layout::MAIN + 9 * layout::BUTTON + STATE, DISABLED, false);
        self.r.set_u8(0x4875e4, 1);
        self.set(layout::MAIN + 8 * layout::BUTTON + STATE, DISABLED, false);
        self.show(layout::MAIN + 11 * layout::BUTTON, true);
    }

    pub(super) fn hide_status(&self, redraw: bool) {
        for player in 0..2 {
            self.set(icon(player, 10) + FLAGS, HIDDEN, true);
        }
        if redraw {
            self.redraw();
        }
    }

    pub(super) fn clear_buttons(&self, panel: u32) {
        for button in self.buttons(panel) {
            self.r.set_u32(button + STATE, 0);
        }
    }

    pub(super) fn select_title(&self, campaign: bool) {
        self.select(titles(campaign), self.r.u16(self.map(campaign) + 20) as i16);
    }

    pub(super) fn highlight(&self, campaign: bool, button: u32) {
        self.clear_buttons(if campaign { 0x48878c } else { 0x488768 });
        self.r.set_u32(
            buttons(campaign).wrapping_add(layout::BUTTON.wrapping_mul(button)) + STATE,
            DOWN,
        );
        // The caption follows saved progress, independent of the highlight.
        self.select_title(campaign);
    }

    fn rows(&self, panel: u32) -> impl Iterator<Item = u32> {
        // Unlike buttons, these two fields are read once per panel.
        let base = self.r.u32(panel + 20);
        let count = if base != 0 {
            self.r.u32(panel + 24) as i32
        } else {
            0
        };
        (0..count).map(move |i| base + i as u32 * ROW_BYTES)
    }

    fn draw_panel(&self, panel: u32) {
        self.paint(self.host.image(self.r, self.r.u32(panel + 8)), panel);
        let campaign = self.campaign();
        let label = match self.r.u32(panel + 32) {
            1 => Some((if campaign { 148 } else { 149 }, 6)),
            2 => Some((if campaign { 147 } else { 148 }, 332)),
            _ => None,
        };
        if let Some((number, x)) = label {
            self.host
                .draw(self.r, self.host.image(self.r, number), [x, 346]);
        }
        for button in self.buttons(panel) {
            self.draw_button(panel, button);
        }
        for row in self.rows(panel) {
            self.draw_row(row);
        }
    }

    pub fn redraw(&self) {
        self.host.return_to_menu();
        if self.r.u8(MENU_ACTIVE) == 0 {
            return;
        }
        self.visibility();
        for i in 0..4 {
            let panel = self.r.u32(self.page() + 4 * i);
            if panel == 0 {
                continue;
            }
            self.draw_panel(panel);
            if i == 1 || i == 2 {
                self.r.clear(PENDING + 3 * (i - 1), 3);
            }
        }
    }

    fn refresh(&self, row: u32, elapsed: u32) {
        let state = row + FLAGS;
        let flags = self.r.u32(state);
        if flags & HIDDEN != 0 {
            return;
        }
        if flags & DIRTY != 0 {
            self.draw_row(row);
            self.set(state, DIRTY, false);
        }
        if self.r.u8(state) & ANIMATED as u8 != 0 && clock::advance(self.r, elapsed) {
            self.step(row, true);
        }
    }

    pub fn tick(&self, elapsed: u32) {
        for i in 0..4 {
            let panel = self.r.u32(self.page() + 4 * i);
            if panel == 0 {
                continue;
            }
            for button in self.buttons(panel) {
                if self.r.u8(button + REPAINT) & 1 != 0 {
                    self.draw_button(panel, button);
                    self.set(button + REPAINT, 1, false);
                }
            }
            for row in self.rows(panel) {
                self.refresh(row, elapsed);
            }
        }
        if self.r.u8(CHANGED) != 0 {
            self.r.clear(PENDING, 6);
        }
        self.set(self.page() + 16, DIRTY, false);
    }
}
