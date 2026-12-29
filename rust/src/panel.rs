//! A modal panel borrows its text for one visit. Only the focus, slider
//! and timeline positions can outlive a visit through the caller's draft.
#[cfg(not(test))]
pub use crate::panel_ffi::{click, compare_replay, note, settings, show};
use core::{ffi::CStr, fmt};

pub const BACK: i32 = -1;
pub const REVERSE: i32 = 100;
pub const MAX_ROWS: usize = 21;
pub const PER_PAGE: usize = 6;
#[cfg(not(test))]
pub type Check = Option<extern "C" fn(*mut core::ffi::c_void) -> i32>;

/// A caption local to the screen that formats it. Leave space for the
/// terminator even when a file name or translated label fills the line.
#[derive(Clone, Copy)]
pub struct Text<const N: usize>([u8; N]);

impl<const N: usize> Text<N> {
    pub const EMPTY: Self = Self([0; N]);

    pub fn new(args: fmt::Arguments<'_>) -> Self {
        use fmt::Write;
        struct Line<'a>(&'a mut [u8]);
        impl Write for Line<'_> {
            fn write_str(&mut self, text: &str) -> fmt::Result {
                let count = text.len().min(self.0.len().saturating_sub(1));
                let (head, rest) = core::mem::take(&mut self.0).split_at_mut(count);
                head.copy_from_slice(&text.as_bytes()[..count]);
                self.0 = rest;
                Ok(())
            }
        }
        let mut line = Self::EMPTY;
        let _ = Line(&mut line.0).write_fmt(args);
        line
    }

    pub fn as_c_str(&self) -> &CStr {
        CStr::from_bytes_until_nul(&self.0).unwrap_or(c"")
    }
}

pub struct Panel<'a> {
    pub title: &'a CStr,
    pub body: &'a CStr,
    pub rows: usize,
    pub focus: i32,
    pub labels: [Option<&'a CStr>; MAX_ROWS],
    pub inactive: u32,
}

impl<'a> Panel<'a> {
    pub fn new(title: &'a CStr, body: &'a CStr, labels: &[&'a CStr]) -> Self {
        let mut menu = Self {
            title,
            body,
            rows: 0,
            focus: 0,
            labels: [None; MAX_ROWS],
            inactive: 0,
        };
        for label in labels {
            menu.push(label);
        }
        menu
    }

    pub fn push(&mut self, label: &'a CStr) {
        if let Some(slot) = self.labels.get_mut(self.rows) {
            *slot = Some(label);
            self.rows += 1;
        }
    }
}

#[derive(Clone, Copy, Default)]
pub struct Caption<'a> {
    pub description: &'a CStr,
    pub date: &'a CStr,
    pub tag: &'a CStr,
    pub saved: bool,
    pub unavailable: bool,
}

#[derive(Clone, Copy)]
pub enum Detail {
    Recording,
    Damaged,
    Delete,
}

pub struct Track {
    pub time_at: extern "C" fn(u32) -> u64,
    pub position: i32,
    pub keyboard: bool,
}

impl Track {
    pub fn new(time_at: extern "C" fn(u32) -> u64) -> Self {
        Self {
            time_at,
            position: -1,
            keyboard: false,
        }
    }
}

pub enum Replay<'a> {
    Library(&'a [Caption<'a>]),
    Empty,
    Info {
        kind: Detail,
        name: &'a CStr,
        description: &'a CStr,
        file: &'a CStr,
        folder: &'a CStr,
    },
    #[cfg(windows)]
    Storage(i32),
    Bookmarks {
        items: &'a [Caption<'a>],
        previous: bool,
    },
    Bookmark {
        note: &'a CStr,
        warning: Option<&'a CStr>,
    },
    Review {
        note: Option<&'a CStr>,
        warning: Option<&'a CStr>,
        clock: &'a CStr,
        progress: i32,
        marks: &'a [i32],
        track: &'a mut Track,
    },
}

pub enum Page<'a> {
    Picker(i32),
    Replay(Replay<'a>),
}

pub struct Values<'a> {
    pub cells: i32,
    pub row: [Option<&'a CStr>; MAX_ROWS],
    pub hints: Option<&'a [&'a CStr]>,
    pub status: Option<&'a CStr>,
    pub page: Page<'a>,
}

impl<'a> Values<'a> {
    fn new(page: Page<'a>) -> Self {
        Self {
            cells: 0,
            row: [None; MAX_ROWS],
            hints: None,
            status: None,
            page,
        }
    }

    pub fn picker(selected: i32) -> Self {
        Self::new(Page::Picker(selected))
    }

    pub fn replay(view: Replay<'a>) -> Self {
        Self::new(Page::Replay(view))
    }
}
