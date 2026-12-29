//! A dialog reads its captions and controls for one action or one paint.
//! A settings callback can change the next view without holding a borrow
//! of the strings, controller state or recorder through the callback.
#![forbid(unsafe_code)]
use crate::panel::{MAX_ROWS, PER_PAGE};
mod borrowed;
pub mod compare;
pub mod controls;
pub mod font;
pub mod guide;
pub mod layout;
pub mod navigation;
pub mod note;
pub mod paint;
pub mod picture;
pub mod screenshots;
#[cfg(test)]
mod tests;

pub const UNMAP: i32 = 11;
pub const REMAP_BACK: i32 = 10;
pub const BUTTON: i32 = 300;
pub const SEEK: i32 = 9;
pub const RESUME: i32 = 0;
pub const TRACK: i32 = 1000;
pub const TRACK_LEFT: i32 = 140;
pub const SLIDER_LEFT: i32 = 192;
pub const SLIDER_RIGHT: i32 = 452;
pub const STEPS: i32 = 20;
pub const CAMERA_CYCLE: i32 = 3;
pub const CAMERA_RESET: i32 = CAMERA_CYCLE + 7;

pub type Line<'a> = &'a [u8];

#[derive(Default, Clone, Copy)]
pub struct Display<'a> {
    pub width: i32,
    pub height: i32,
    pub first_hd: i32,
    pub locked: bool,
    pub aspect: Line<'a>,
    pub status: Line<'a>,
    pub pickers: u32,
    pub descriptions: Option<[Line<'a>; MAX_ROWS]>,
    pub brightness: i32,
}

#[derive(Default, Clone, Copy, PartialEq, Eq, Debug)]
#[repr(i32)]
pub enum Screen {
    #[default]
    Library,
    Empty,
    Recording,
    Damaged,
    Delete,
    Storage,
    Bookmarks,
    Bookmark,
    Editor,
    Review,
}

#[derive(Default, Clone, Copy)]
pub struct Card<'a> {
    pub description: Line<'a>,
    pub date: Line<'a>,
    pub tag: Line<'a>,
    pub saved: bool,
    pub unavailable: bool,
}

#[derive(Clone, Copy, Default)]
pub struct Replay<'a> {
    pub screen: Screen,
    pub status: Option<Line<'a>>,
    pub cards: [Card<'a>; PER_PAGE],
    pub count: i32,
    pub previous: bool,
    pub info: [Line<'a>; 4],
    pub selected: i32,
    pub note: Option<Line<'a>>,
    pub warning: Option<Line<'a>>,
    pub clock: Line<'a>,
    pub progress: i32,
    pub caret: i32,
    pub marks: &'a [i32],
    pub time_at: Option<extern "C" fn(u32) -> u64>,
}
impl Replay<'_> {
    pub fn track_y(&self) -> i32 {
        if self.note.is_some() { 173 } else { 252 }
    }
    pub fn has_track(&self) -> bool {
        self.screen == Screen::Review && self.time_at.is_some()
    }
}

#[derive(Clone, Copy, Default, PartialEq, Eq, Debug)]
#[repr(i32)]
pub enum Control {
    #[default]
    Home,
    Preset,
    Test,
    Pause,
    Keyboard,
    Remap,
    Sticks,
}

#[derive(Clone, Copy, Default)]
pub struct Keys<'a> {
    pub names: [[Line<'a>; 14]; 2],
    pub players: u32,
    pub shared: [u32; 2],
}

#[derive(Clone, Copy, Default)]
pub struct Device<'a> {
    pub instance: u32,
    pub count: i32,
    pub connected: bool,
    pub start: bool,
    pub held: u32,
    pub buttons: u32,
    pub stick: i32,
    pub right_stick: i32,
    pub percent: [i32; 6],
    pub input: Line<'a>,
}

#[derive(Clone, Copy, Default)]
pub struct Controls<'a> {
    pub page: Control,
    pub direct: bool,
    pub report_shortcut: bool,
    pub listening: bool,
    pub follow_auto: bool,
    pub report_f9: bool,
    pub bindings: [u8; 12],
    pub left: u8,
    pub right: u8,
    pub deadzone: u8,
    pub info: Device<'a>,
    pub keys: Keys<'a>,
}

#[derive(Default, Clone, Copy)]
pub enum Page<'a> {
    #[default]
    Message,
    Rows,
    Picker(i32),
    Home(Line<'a>),
    Display(Display<'a>),
    Audio([i32; 3]),
    Replay(Replay<'a>),
    Camera(u32),
    Control(Controls<'a>),
    Guide,
}

#[derive(Clone, Copy, Default)]
pub struct Dialog<'a> {
    pub title: Line<'a>,
    pub body: Line<'a>,
    pub rows: i32,
    pub labels: [Line<'a>; MAX_ROWS],
    pub inactive: u32,
    pub cells: i32,
    pub values: [Option<Line<'a>>; MAX_ROWS],
    pub hints: Option<[Line<'a>; MAX_ROWS]>,
    pub page: Page<'a>,
}
impl<'a> Dialog<'a> {
    pub fn label(&self, row: i32) -> Line<'a> {
        self.labels.get(row as usize).copied().unwrap_or_default()
    }
    pub fn value(&self, row: i32) -> Option<Line<'a>> {
        self.values.get(row as usize).copied().flatten()
    }
    pub fn hint(&self, row: i32) -> Line<'a> {
        self.hints
            .as_ref()
            .and_then(|h| h.get(row as usize))
            .copied()
            .unwrap_or_default()
    }
    pub fn enabled(&self, row: i32) -> bool {
        (0..self.rows).contains(&row) && self.inactive & (1 << row) == 0
    }
    pub fn controls(&self) -> Option<&Controls<'a>> {
        if let Page::Control(view) = &self.page {
            Some(view)
        } else {
            None
        }
    }
    pub fn replay(&self) -> Option<&Replay<'a>> {
        if let Page::Replay(view) = &self.page {
            Some(view)
        } else {
            None
        }
    }
    pub fn custom(&self) -> bool {
        !matches!(self.page, Page::Message | Page::Rows | Page::Picker(_))
    }
    pub fn has_values(&self) -> bool {
        !matches!(self.page, Page::Message | Page::Guide | Page::Control(_))
    }
}

#[derive(Default, Clone, Copy, PartialEq, Eq, Debug)]
pub struct Rect {
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
}
impl Rect {
    pub const fn new(x: i32, y: i32, w: i32, h: i32) -> Self {
        Self { x, y, w, h }
    }
    pub fn contains(self, x: f64, y: f64) -> bool {
        x >= f64::from(self.x)
            && x < f64::from(self.x + self.w)
            && y >= f64::from(self.y)
            && y < f64::from(self.y + self.h)
    }
}
