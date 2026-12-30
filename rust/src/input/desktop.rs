//! Physical bindings update immediately. A menu receives only in-bounds
//! pointer messages and at most one redraw after queued input. Closing
//! drains older messages and suppresses further posts.
use super::edges::Edges;
use super::keyboard::{self, Shortcuts};
use crate::{frontend::results::Buttons, records::Records};

const PRESSED: u8 = 0x80;
const TOGGLED: u8 = 1;
const CAPACITY: usize = 1024;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Event {
    Motion {
        x: i32,
        y: i32,
    },
    Button {
        x: i32,
        y: i32,
        button: u32,
        down: bool,
    },
    Redraw,
    Close,
}

pub struct Desktop {
    keys: [u8; 256],
    pub(super) edges: Edges,
    shortcuts: Shortcuts,
    width: i32,
    height: i32,
    pointer: (i32, i32),
    pub(crate) results: Option<Buttons>,
    queue: [Option<Event>; CAPACITY],
    head: usize,
    count: usize,
    dirty: bool,
    closing: bool,
}

impl Desktop {
    pub const fn new() -> Self {
        Self {
            keys: [0; 256],
            edges: Edges::new(),
            shortcuts: Shortcuts::new(),
            width: 0,
            height: 0,
            pointer: (0, 0),
            results: None,
            queue: [None; CAPACITY],
            head: 0,
            count: 0,
            dirty: false,
            closing: false,
        }
    }
    pub fn begin(&mut self, width: i32, height: i32) {
        self.results = None;
        self.width = width;
        self.height = height;
        self.head = 0;
        self.count = 0;
        self.dirty = false;
        self.closing = false;
    }
    pub fn active(&self) -> bool {
        self.width > 0 && self.height > 0
    }
    fn post(&mut self, event: Event) {
        if !self.active() || self.closing {
            return;
        }
        if self.count == CAPACITY {
            self.head = (self.head + 1) % CAPACITY;
            self.count -= 1;
        }
        self.queue[(self.head + self.count) % CAPACITY] = Some(event);
        self.count += 1;
    }
    pub fn close(&mut self) {
        if self.active() {
            self.post(Event::Close);
            self.closing = true;
        }
    }
    pub fn invalidate(&mut self) {
        if self.active() {
            self.dirty = true;
        }
    }
    pub fn next(&mut self) -> Option<Event> {
        if self.count > 0 {
            let item = self.queue[self.head].take();
            self.head = (self.head + 1) % CAPACITY;
            self.count -= 1;
            return item;
        }
        if self.dirty && !self.closing {
            self.dirty = false;
            return Some(Event::Redraw);
        }
        None
    }
    pub fn bits(&self, key: u8) -> u8 {
        self.keys[usize::from(key)]
    }
    pub fn set_held(&mut self, key: u8, down: bool) {
        let entry = &mut self.keys[usize::from(key)];
        *entry = (*entry & TOGGLED) | if down { PRESSED } else { 0 };
    }
    pub fn key(&mut self, key: u8, down: bool) {
        if down && self.bits(key) & PRESSED == 0 {
            self.keys[usize::from(key)] ^= TOGGLED;
        }
        self.set_held(key, down);
        if (0xa0..=0xa5).contains(&key) {
            // Left/right Shift, Control and Alt also feed generic bindings.
            self.set_held(0x10 + (key - 0xa0) / 2, down);
        }
    }
    pub fn position(&self) -> (i32, i32) {
        self.pointer
    }
    pub fn pointer(&mut self, code: u32, x: i32, y: i32) {
        self.pointer = (x, y);
        let event = match code {
            0x200 => Event::Motion { x, y },
            0x201 | 0x202 => self.button(x, y, 1, 1, code == 0x201),
            // Right and middle use opposite numbers in controls and menus.
            0x204 | 0x205 => self.button(x, y, 2, 4, code == 0x204),
            0x207 | 0x208 => self.button(x, y, 4, 2, code == 0x207),
            _ => return,
        };
        if (0..self.width).contains(&x) && (0..self.height).contains(&y) {
            self.post(event);
        }
    }
    fn button(&mut self, x: i32, y: i32, key: u8, button: u32, down: bool) -> Event {
        if down {
            self.keys[usize::from(key)] ^= TOGGLED;
        }
        self.set_held(key, down);
        Event::Button { x, y, button, down }
    }
    pub fn sample(&self, r: Records<'_>) {
        keyboard::sample(r, |key| self.bits(key) & PRESSED != 0);
    }
    pub fn reset_shortcuts(&mut self) {
        self.shortcuts = Shortcuts::new();
    }
    pub fn shortcut(&mut self) -> u32 {
        self.shortcuts
            .poll(|key| self.keys[usize::from(key)] & PRESSED != 0)
    }
}

#[cfg(test)]
mod tests;
