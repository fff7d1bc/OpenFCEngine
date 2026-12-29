//! SDL delivers composed text independently of keys. A draft belongs
//! only to this visit, and uses the same alphabet as the file format.
use super::{Dialog, Line, Page, Replay, Screen};
use crate::{
    input::scan::Scan,
    panel::Text,
    replay::{NOTE, v1::note_char},
};

#[derive(Clone, Copy)]
pub struct Draft {
    bytes: [u8; NOTE],
    len: usize,
    limit: usize,
    caret: usize,
    warning: Option<&'static [u8]>,
}

impl Draft {
    pub fn new(capacity: usize) -> Self {
        Self {
            bytes: [0; NOTE],
            len: 0,
            limit: capacity.saturating_sub(1).min(NOTE),
            caret: 0,
            warning: None,
        }
    }
    pub fn text(&self) -> &[u8] {
        &self.bytes[..self.len]
    }
    pub fn blank(&self) -> bool {
        self.text().iter().all(|&b| b == b' ')
    }
    fn changed(&mut self, focus: &mut i32, before: usize) {
        if self.len != before {
            *focus = 0
        }
        if self.blank() {
            *focus = 1
        }
    }
    pub fn insert(&mut self, focus: &mut i32, bytes: &[u8]) {
        self.warning = None;
        let before = self.len;
        for byte in bytes {
            let letter = byte.to_ascii_uppercase();
            if !note_char(letter) {
                self.warning = Some(b"UNSUPPORTED CHARACTER SKIPPED.");
                continue;
            }
            if self.len == self.limit {
                self.warning = Some(b"NOTE FULL. ERASE A CHARACTER TO ADD MORE.");
                break;
            }
            self.bytes.copy_within(self.caret..self.len, self.caret + 1);
            self.bytes[self.caret] = letter;
            self.caret += 1;
            self.len += 1;
        }
        self.changed(focus, before)
    }
    pub fn key(&mut self, focus: &mut i32, key: Scan) -> Option<bool> {
        let before = self.len;
        match key {
            Scan::SPACE => return Some(false),
            Scan::LEFT => self.caret = self.caret.saturating_sub(1),
            Scan::RIGHT => self.caret = (self.caret + 1).min(self.len),
            Scan::HOME => self.caret = 0,
            Scan::END => self.caret = self.len,
            Scan::BACKSPACE | Scan::DELETE => {
                if key == Scan::BACKSPACE {
                    if self.caret == 0 {
                        return Some(false);
                    }
                    self.caret -= 1;
                }
                if self.caret < self.len {
                    self.bytes.copy_within(self.caret + 1..self.len, self.caret);
                    self.len -= 1;
                }
            }
            _ => return None,
        }
        self.warning = None;
        self.changed(focus, before);
        Some(true)
    }
    pub fn visit<R>(&self, f: impl FnOnce(&Dialog<'_>) -> R) -> R {
        let body = Text::<48>::new(format_args!(
            "TYPE ON THE KEYBOARD    {} / {}",
            self.len, self.limit
        ));
        let replay = Replay {
            screen: Screen::Editor,
            note: Some(self.text()),
            caret: self.caret as i32,
            warning: self.warning,
            ..Replay::default()
        };
        let mut d = Dialog {
            title: b"BOOKMARK NOTE",
            body: body.as_c_str().to_bytes(),
            rows: 2,
            inactive: u32::from(self.blank()),
            page: Page::Replay(replay),
            ..Dialog::default()
        };
        d.labels[0] = b"SAVE NOTE";
        d.labels[1] = b"CANCEL";
        f(&d)
    }
}

pub const ROWS: usize = 6;
pub const CELLS: usize = 54;
const _: () = assert!(NOTE <= ROWS * CELLS);

/// Keep every space so the rendered caret still indexes the draft.
/// A word break is allowed only if the rest still fits below it.
pub fn wrap(text: &[u8]) -> ([Line<'_>; ROWS], usize) {
    let mut lines: [Line<'_>; ROWS] = [b""; ROWS];
    let mut left = &text[..text.len().min(NOTE)];
    for (i, row) in lines.iter_mut().enumerate() {
        let mut width = left.len().min(CELLS);
        if left.len() > CELLS {
            let min = (CELLS / 2).max(left.len().saturating_sub((ROWS - i - 1) * CELLS));
            if let Some(index) = left[min - 1..CELLS].iter().rposition(|&b| b == b' ') {
                width = min + index
            }
        }
        (*row, left) = left.split_at(width);
        if left.is_empty() {
            return (lines, i + 1);
        }
    }
    (lines, ROWS)
}
