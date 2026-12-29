//! A press starts a gesture. A release must hit the same button and
//! direction, except when dragging a slider or selecting a timeline point.
use super::{
    layout::{Layout, position, slider},
    *,
};
use crate::{
    input::scan::{Modifiers, Scan},
    panel::{BACK, REVERSE},
};

mod keyboard;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Action {
    Stay,
    Click,
    Leave(i32),
    Back,
    Stop,
}
impl Action {
    pub fn exit(self) -> Option<i32> {
        match self {
            Self::Stay | Self::Click => None,
            Self::Back | Self::Stop => Some(BACK),
            Self::Leave(i) => Some(i),
        }
    }
    pub fn audible(self, d: &Dialog<'_>) -> bool {
        match self {
            Self::Click | Self::Back => true,
            Self::Leave(i) => {
                i >= 0
                    && (!(REVERSE..BUTTON).contains(&i)
                        || d.value(i % REVERSE).is_some()
                        || d.controls().is_some_and(|c| c.page == Control::Sticks))
            }
            _ => false,
        }
    }
}

#[derive(Clone, Copy, Default, PartialEq, Eq, Debug)]
pub struct Adjustment {
    pub dragging: i32,
    pub level: i32,
    pub preview: i32,
    pub keyboard: bool,
}
impl Adjustment {
    pub const IDLE: Self = Self {
        dragging: -1,
        level: 0,
        preview: -1,
        keyboard: false,
    };
}

#[derive(Clone, Copy)]
pub struct Cursor {
    pub focus: i32,
    pub topic: i32,
    pub layout: Layout,
    pub changes: Adjustment,
    pub dirty: bool,
    pressed: i32,
    direction: i32,
}
impl Cursor {
    pub fn begin(d: &Dialog<'_>, focus: i32, changes: Adjustment) -> Option<Self> {
        let layout = Layout::new(d)?;
        let mut next = Self {
            focus: focus.clamp(0, d.rows - 1),
            topic: 0,
            layout,
            changes,
            dirty: true,
            pressed: -1,
            direction: 0,
        };
        if !d.enabled(next.focus) {
            next.step(d, 1)
        }
        Some(next)
    }
    fn preview(&mut self, position: i32, keyboard: bool) {
        self.dirty |= self.changes.preview != position || self.changes.keyboard != keyboard;
        self.changes.preview = position;
        self.changes.keyboard = keyboard
    }
    pub fn blur(&mut self, d: &Dialog<'_>) {
        self.pressed = -1;
        if matches!(d.page, Page::Audio(_)) {
            self.changes.dragging = -1;
            self.dirty = true
        }
        if d.has_track() {
            self.preview(-1, false)
        }
    }
    pub fn wheel(&mut self, d: &Dialog<'_>, y: i32, flipped: bool) {
        if y == 0 {
            return;
        }
        if d.has_track() {
            self.pressed = -1;
            self.preview(-1, false)
        }
        self.step(d, if (y > 0) ^ flipped { -1 } else { 1 });
    }
    pub fn motion(&mut self, d: &Dialog<'_>, x: f64, y: f64) {
        let hit = self.layout.hit(d, x, y);
        if d.has_track() {
            self.preview(if hit == SEEK { position(x) } else { -1 }, false);
            if hit == SEEK || self.pressed == SEEK {
                return;
            }
        }
        if self.changes.dragging >= 0 {
            if hit == self.pressed {
                let level = slider(x);
                self.dirty |= self.changes.level != level;
                self.changes.level = level
            }
        } else if hit >= 0 && hit != self.focus {
            self.focus = hit;
            self.dirty = true
        }
    }
    pub fn right_click(&mut self, d: &Dialog<'_>) -> Action {
        if d.has_track() && (self.changes.keyboard || self.pressed == SEEK) {
            self.pressed = -1;
            self.preview(-1, false);
            Action::Stay
        } else {
            Action::Back
        }
    }
    pub fn press(&mut self, d: &Dialog<'_>, x: f64, y: f64) {
        let hit = self.layout.hit(d, x, y);
        self.pressed = hit;
        if d.has_track() {
            self.preview(if hit == SEEK { position(x) } else { -1 }, false);
            if hit == SEEK {
                return;
            }
        }
        if hit < 0 {
            return;
        }
        self.focus = hit;
        self.direction = self.layout.direction(d, hit, x);
        self.dirty = true;
        if matches!(d.page, Page::Audio(_)) && hit < 3 {
            if (f64::from(SLIDER_LEFT - 4)..=f64::from(SLIDER_RIGHT + 4)).contains(&x) {
                self.changes.dragging = hit;
                self.changes.level = slider(x)
            } else if self.direction == 0 {
                self.pressed = -1
            }
        }
    }
    pub fn release(&mut self, d: &Dialog<'_>, x: f64, y: f64) -> Action {
        let pressed = core::mem::replace(&mut self.pressed, -1);
        let hit = self.layout.hit(d, x, y);
        if d.has_track() && pressed == SEEK {
            if hit == SEEK {
                self.changes.preview = position(x);
                return Action::Leave(SEEK);
            }
            self.preview(-1, false);
            return Action::Stay;
        }
        if pressed < 0 || hit != pressed {
            if matches!(d.page, Page::Audio(_)) {
                self.changes.dragging = -1;
                self.dirty = true
            }
            return Action::Stay;
        }
        if matches!(d.page, Page::Guide) && pressed != d.rows - 1 {
            return Action::Click;
        }
        if self.changes.dragging >= 0 {
            self.changes.level = slider(x)
        } else if self.layout.direction(d, pressed, x) != self.direction {
            return Action::Stay;
        }
        self.focus = pressed;
        let modifier = if self.direction < 0 {
            REVERSE
        } else if self.direction > 0 && d.replay().is_some() && d.value(pressed).is_some() {
            2 * REVERSE
        } else {
            0
        };
        Action::Leave(pressed + modifier)
    }
}

pub fn shortcut(key: Scan, mods: Modifiers) -> bool {
    mods.alt() && matches!(key, Scan::TAB | Scan::RETURN | Scan::KEYPAD_ENTER)
}
impl Dialog<'_> {
    fn has_track(&self) -> bool {
        self.replay().is_some_and(Replay::has_track)
    }
}
