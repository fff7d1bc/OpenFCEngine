//! Ownership of short-lived keyboard edges. A setup panel and a live
//! pilot can share the physical keyboard but publish different actions.
use super::{
    desktop::Desktop,
    scan::{Modifiers, Scan},
};

pub struct Edges {
    modified: [bool; 3],
    pause: bool,
    temporary: bool,
}

impl Edges {
    pub const fn new() -> Self {
        Self {
            modified: [false; 3],
            pause: false,
            temporary: false,
        }
    }
}

#[derive(Clone, Copy, Debug)]
pub struct Key {
    pub scan: Scan,
    pub modifiers: Modifiers,
    pub down: bool,
    pub repeat: bool,
    pub from_pad: bool,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Shortcut {
    Continue,
    PassToScreen,
    Consume,
    ReservedTab,
}

impl Desktop {
    pub fn held(&self, key: u8) -> bool {
        self.bits(key) & 0x80 != 0
    }

    /// Keep a shortcut's repeats and release even if Alt lifts first.
    /// A new press replaces a release lost in a panel or another window.
    pub fn reserve(&mut self, key: Key) -> Shortcut {
        let slot = match key.scan {
            Scan::RETURN => 0,
            Scan::KEYPAD_ENTER => 1,
            Scan::TAB => 2,
            _ => return Shortcut::Continue,
        };
        if key.from_pad {
            return Shortcut::Continue;
        }
        let tab = key.scan == Scan::TAB;
        let alt = key.modifiers.alt();
        if key.down && key.repeat {
            if alt || self.edges.modified[slot] {
                return Shortcut::Consume;
            }
        } else if key.down {
            self.edges.modified[slot] = alt || (tab && self.held(0x12));
            if tab && self.edges.modified[slot] {
                return Shortcut::ReservedTab;
            }
        }
        if !self.edges.modified[slot] {
            return Shortcut::Continue;
        }
        if !key.down {
            self.edges.modified[slot] = false;
        }
        if tab || (key.scan == Scan::RETURN && !key.down) {
            Shortcut::Consume
        } else {
            // The presenter toggles fullscreen on Return down. Keypad
            // Enter goes through both ways without activating setup.
            Shortcut::PassToScreen
        }
    }

    /// Capture the side of each modifier before the display sends the
    /// generic key. Ctrl+GUI is reserved by the presenter.
    pub fn bind(&mut self, key: Key, live: bool) {
        if let Some(results) = &mut self.results {
            results.key(key);
        }
        if key.scan == Scan::ESCAPE && key.down && live && !self.held(0x1b) {
            self.edges.pause = true;
        }
        let binding = match key.scan {
            Scan::LEFT_SHIFT => 0xa0,
            Scan::RIGHT_SHIFT => 0xa1,
            Scan::LEFT_CTRL | Scan::RIGHT_CTRL if key.down && key.modifiers.gui() => return,
            Scan::LEFT_CTRL => 0xa2,
            Scan::RIGHT_CTRL => 0xa3,
            Scan::APPLICATION | Scan::MENU => 0x5d,
            Scan::HELP => 0x2f,
            _ => return,
        };
        self.set_held(binding, key.down);
    }

    /// Setup owns navigation, but a direction held through a mission
    /// start must resolve against the first gameplay binding table.
    pub fn setup_arrow(&mut self, key: Key) {
        let id = key.scan.binding();
        if (0x25..=0x28).contains(&id) {
            self.set_held(id, key.down);
        }
    }

    pub fn before_sample(&mut self, live: bool) -> bool {
        // Either release clears the generic key in the presenter. Restore
        // it if the opposite side is down. Keep a generic-only hold.
        for (pair, generic) in [(0xa0, 0x10), (0xa2, 0x11)] {
            if self.held(pair) || self.held(pair + 1) {
                self.set_held(generic, true);
            }
        }
        let pulse = self.edges.pause && live && !self.held(0x1b);
        self.edges.pause = false;
        if pulse {
            self.set_held(0x1b, true);
            self.edges.temporary = true;
        }
        pulse
    }

    pub fn after_sample(&mut self) {
        if self.edges.temporary {
            self.set_held(0x1b, false);
            self.edges.temporary = false;
        }
    }

    pub fn lose_focus(&mut self) -> (usize, usize) {
        if let Some(results) = &mut self.results {
            results.blur();
        }
        self.edges.pause = false;
        self.edges.temporary = false;
        let mut held = 0;
        let mut remaining = 0;
        for key in 1..=u8::MAX {
            if self.held(key) {
                held += 1;
                self.set_held(key, false);
            }
            remaining += usize::from(self.held(key));
        }
        (held, remaining)
    }
}

#[cfg(test)]
mod tests;
