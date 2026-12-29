use super::*;

fn confirm(key: Scan) -> bool {
    matches!(key, Scan::RETURN | Scan::KEYPAD_ENTER | Scan::SPACE)
}
fn across(key: Scan) -> bool {
    matches!(key, Scan::LEFT | Scan::RIGHT)
}

impl Cursor {
    pub(super) fn step(&mut self, d: &Dialog<'_>, delta: i32) {
        self.dirty = true;
        if matches!(d.page, Page::Keypad(_)) {
            self.focus = (self.focus + d.rows + 4 * delta) % d.rows;
            return;
        }
        if d.controls().is_some_and(|c| c.page == Control::Remap) {
            self.remap(d, if delta > 0 { Scan::DOWN } else { Scan::UP });
            return;
        }
        for _ in 0..d.rows {
            self.focus = (self.focus + d.rows + delta) % d.rows;
            if d.enabled(self.focus) {
                break;
            }
        }
    }
    /// The Unmap column skips missing per-action controls. Back spans both.
    fn remap(&mut self, d: &Dialog<'_>, key: Scan) -> bool {
        let mut right = self.focus >= UNMAP;
        let mut row = if right {
            self.focus - UNMAP
        } else {
            self.focus
        };
        match key {
            Scan::LEFT | Scan::RIGHT => right = key == Scan::RIGHT,
            Scan::UP => row = (row + REMAP_BACK) % (REMAP_BACK + 1),
            Scan::DOWN => row = (row + 1) % (REMAP_BACK + 1),
            _ => return false,
        }
        self.focus = if right && row != REMAP_BACK && d.enabled(row + UNMAP) {
            row + UNMAP
        } else {
            row
        };
        self.dirty = true;
        true
    }
    fn control(&mut self, d: &Dialog<'_>, page: Control, key: Scan) -> Option<Action> {
        if page == Control::Test {
            return Some(Action::Stay);
        }
        if page == Control::Remap {
            if matches!(key, Scan::DELETE | Scan::BACKSPACE) {
                let item = if self.focus < REMAP_BACK {
                    self.focus + UNMAP
                } else {
                    self.focus
                };
                return Some(if item != REMAP_BACK && d.enabled(item) {
                    Action::Leave(item)
                } else {
                    Action::Stay
                });
            }
            if self.remap(d, key) {
                return Some(Action::Stay);
            }
        }
        let f = self.focus;
        if across(key) {
            let right = i32::from(key == Scan::RIGHT);
            match page {
                Control::Sticks if f != 2 => return None,
                Control::Home => self.focus = f - f % 2 + right,
                Control::Preset => self.focus = (f + 2 - right) % 3,
                _ => {}
            }
        } else if page == Control::Home {
            self.focus = match key {
                Scan::UP => {
                    if f < 2 {
                        7 - f
                    } else {
                        f - 2
                    }
                }
                Scan::DOWN => {
                    if f >= 6 {
                        7 - f
                    } else {
                        f + 2
                    }
                }
                _ => return None,
            }
        } else {
            return None;
        }
        self.dirty = true;
        Some(Action::Stay)
    }
    /// Disabled effects can occupy the entire right column at 480p.
    /// Keep focus when there is no reachable neighbour across the gap.
    fn column(&self, d: &Dialog<'_>, right: bool, middle: i32, single: bool) -> i32 {
        let bottom = d.rows - if single { 1 } else { 2 };
        if !single && self.focus >= bottom {
            return bottom + i32::from(right);
        }
        let center = |row| {
            let b = d.rect(row);
            b.y + b.h / 2
        };
        let from = center(self.focus);
        let rows = if right { middle..bottom } else { 0..middle };
        rows.filter(|&row| d.enabled(row))
            .min_by_key(|&row| (center(row) - from).abs())
            .unwrap_or(self.focus)
    }
    fn neighbour(&self, d: &Dialog<'_>, right: bool) -> i32 {
        let here = d.rect(self.focus);
        let mut nearest = 640;
        let mut focus = self.focus;
        for row in (0..d.rows).filter(|&i| d.enabled(i)) {
            let other = d.rect(row);
            let step = if right {
                other.x - here.x
            } else {
                here.x - other.x
            };
            if other.y == here.y && step > 0 && step < nearest {
                nearest = step;
                focus = row
            }
        }
        focus
    }
    fn horizontal(&mut self, d: &Dialog<'_>, right: bool) -> bool {
        match &d.page {
            Page::Network | Page::Join(_) | Page::Results => {
                self.step(d, if right { 1 } else { -1 })
            }
            Page::Keypad(_) => self.focus = self.neighbour(d, right),
            Page::Lobby(_) if self.focus >= d.rows - 2 => self.focus = self.neighbour(d, right),
            Page::Replay(v) if !v.paged(d.rows) && d.value(self.focus).is_none() => {
                self.focus = self.neighbour(d, right)
            }
            Page::Display(v) => {
                self.focus = self.column(d, right, v.first_hd, v.descriptions.is_some())
            }
            Page::Camera(_) => self.focus = self.column(d, right, CAMERA_CYCLE, false),
            Page::Picker(_) | Page::Guide => self.step(d, if right { 1 } else { -1 }),
            Page::Home(_) if self.focus != 3 => {
                if self.focus < d.rows - 2 {
                    return true;
                }
                self.focus = d.rows - 2 + i32::from(right)
            }
            _ => return false,
        }
        self.dirty = true;
        true
    }
    fn seek(&mut self, replay: &Replay<'_>, key: Scan, shift: bool) -> Option<Action> {
        if matches!(key, Scan::LEFT_SHIFT | Scan::RIGHT_SHIFT) {
            return Some(Action::Stay);
        }
        let editing = self.changes.keyboard;
        let choosing = editing || self.pressed == SEEK;
        self.pressed = -1;
        if matches!(key, Scan::HOME | Scan::END) || across(key) && (editing || self.focus == RESUME)
        {
            let pos = if editing {
                self.changes.preview
            } else {
                replay.progress
            };
            let delta = if shift { 1 } else { 50 };
            let next = match key {
                Scan::HOME => 0,
                Scan::END => TRACK,
                Scan::LEFT => pos.saturating_sub(delta),
                _ => pos.saturating_add(delta),
            };
            self.focus = RESUME;
            self.preview(next.clamp(0, TRACK), true);
            return Some(Action::Stay);
        }
        if editing && confirm(key) {
            return Some(Action::Leave(SEEK));
        }
        self.preview(-1, false);
        (choosing && key == Scan::ESCAPE).then_some(Action::Stay)
    }

    pub fn key(&mut self, d: &Dialog<'_>, key: Scan, mods: Modifiers, capture: bool) -> Action {
        if shortcut(key, mods) {
            return Action::Stay;
        }
        if let Some(replay) = d.replay().filter(|v| v.has_track())
            && let Some(action) = self.seek(replay, key, mods.shift())
        {
            return action;
        }
        if self.changes.dragging >= 0 {
            self.pressed = -1;
            self.changes.dragging = -1;
            self.dirty = true;
        }
        if key == Scan::ESCAPE {
            return Action::Back;
        }
        if matches!(d.page, Page::Guide) && self.focus != d.rows - 1 && confirm(key) {
            self.step(d, 1);
            return Action::Click;
        }
        if let Some(view) = d.controls()
            && let Some(action) = self.control(d, view.page, key)
        {
            return action;
        }
        if across(key) && (self.horizontal(d, key == Scan::RIGHT) || capture) {
            return Action::Stay;
        }
        match key {
            Scan::DOWN => self.step(d, 1),
            Scan::TAB => self.step(d, if mods.shift() { -1 } else { 1 }),
            Scan::UP => self.step(d, -1),
            _ if (across(key) || confirm(key)) && d.enabled(self.focus) => {
                let modifier = match key {
                    Scan::LEFT => REVERSE,
                    Scan::RIGHT => 2 * REVERSE,
                    _ => 0,
                };
                return Action::Leave(self.focus + modifier);
            }
            _ => {}
        }
        Action::Stay
    }
}
