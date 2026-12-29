//! Native browser and transport menus share the same borrowed strings
//! as the renderer. No pointer table or separate playback model is needed.
use super::{Card, Dialog, Page, Replay, Screen, navigation::Adjustment};
use crate::panel;
use core::ffi::CStr;

impl<'a> Dialog<'a> {
    pub fn from_panel(p: &panel::Panel<'a>) -> Self {
        Self {
            rows: p.rows as i32,
            title: p.title.to_bytes(),
            body: p.body.to_bytes(),
            inactive: p.inactive,
            labels: p.labels.map(|s| s.unwrap_or(c"").to_bytes()),
            ..Self::default()
        }
    }
    pub fn with_values(&mut self, values: &'a panel::Values<'_>) -> Adjustment {
        self.cells = values.cells;
        self.values = values.row.map(|s| s.map(CStr::to_bytes));
        self.hints = values
            .hints
            .map(|lines| core::array::from_fn(|i| lines.get(i).copied().unwrap_or(c"").to_bytes()));
        let mut changes = Adjustment::IDLE;
        self.page = match &values.page {
            panel::Page::Picker(i) => Page::Picker(*i),
            panel::Page::Replay(view) => {
                let mut v = Replay {
                    status: values.status.map(CStr::to_bytes),
                    ..Replay::default()
                };
                match view {
                    panel::Replay::Library(items) | panel::Replay::Bookmarks { items, .. } => {
                        if let panel::Replay::Bookmarks { previous, .. } = view {
                            v.screen = Screen::Bookmarks;
                            v.previous = *previous
                        }
                        for (card, row) in v.cards.iter_mut().zip(*items) {
                            *card = Card {
                                description: row.description.to_bytes(),
                                date: row.date.to_bytes(),
                                tag: row.tag.to_bytes(),
                                saved: row.saved,
                                unavailable: row.unavailable,
                            };
                            v.count += 1
                        }
                    }
                    panel::Replay::Empty => v.screen = Screen::Empty,
                    panel::Replay::Info {
                        kind,
                        name,
                        description,
                        file,
                        folder,
                    } => {
                        v.screen = match kind {
                            panel::Detail::Recording => Screen::Recording,
                            panel::Detail::Damaged => Screen::Damaged,
                            panel::Detail::Delete => Screen::Delete,
                        };
                        v.info = [
                            name.to_bytes(),
                            description.to_bytes(),
                            file.to_bytes(),
                            folder.to_bytes(),
                        ]
                    }
                    #[cfg(windows)]
                    panel::Replay::Storage(i) => {
                        v.screen = Screen::Storage;
                        v.selected = *i
                    }
                    panel::Replay::Bookmark { note, warning } => {
                        v.screen = Screen::Bookmark;
                        v.note = Some(note.to_bytes());
                        v.warning = warning.map(CStr::to_bytes)
                    }
                    panel::Replay::Review {
                        note,
                        warning,
                        clock,
                        progress,
                        marks,
                        track,
                    } => {
                        v.screen = Screen::Review;
                        v.note = note.map(CStr::to_bytes);
                        v.warning = warning.map(CStr::to_bytes);
                        v.clock = clock.to_bytes();
                        v.progress = *progress;
                        v.marks = marks;
                        v.time_at = Some(track.time_at);
                        changes.preview = track.position.clamp(-1, super::TRACK);
                        changes.keyboard = track.keyboard
                    }
                }
                Page::Replay(v)
            }
        };
        changes
    }
}
