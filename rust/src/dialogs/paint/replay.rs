use super::*;

fn footer(f: &Frame<'_>, v: &Replay<'_>) -> &'static [u8] {
    let pad = f.connected;
    if v.has_track() && f.cursor.changes.keyboard {
        if pad {
            b"LEFT / RIGHT   TIME     A   JUMP     B   CANCEL"
        } else {
            b"LEFT / RIGHT   TIME     HOME / END     ENTER   JUMP     ESC   CANCEL"
        }
    } else if v.has_track() && f.cursor.changes.preview >= 0 {
        b"CLICK OR DRAG TO A NEW TIME"
    } else if v.screen == Screen::Editor {
        b"UP / DOWN   MOVE     ENTER   SELECT     ESC   CANCEL"
    } else if v.screen == Screen::Library && f.cursor.focus == v.count {
        if pad {
            b"LEFT / RIGHT   FILTER     A   SHOW LIST     B   BACK"
        } else {
            b"LEFT / RIGHT   FILTER     ENTER   SHOW LIST     ESC   BACK"
        }
    } else if v.paged(f.dialog.rows) {
        if pad {
            b"LEFT / RIGHT   PAGE     A   SELECT     B   BACK"
        } else {
            b"LEFT / RIGHT   PAGE     ENTER   SELECT     ESC   BACK"
        }
    } else if v.screen == Screen::Review {
        if pad {
            b"D-PAD   MOVE     A   SELECT     B   RESUME"
        } else {
            b"ARROWS   MOVE     ENTER   SELECT     ESC   RESUME"
        }
    } else if pad {
        b"D-PAD   MOVE      A   SELECT      B   BACK"
    } else {
        b"ARROWS   MOVE      ENTER   SELECT      ESC   BACK"
    }
}

impl<C: Canvas> Paint<'_, C> {
    fn replay_setting(&mut self, f: &Frame<'_>, row: i32, b: Rect, value: &[u8], picker: bool) {
        let focus = f.cursor.focus == row;
        let (x, y, w) = (b.x * 2, b.y * 2 + b.h, b.w * 2);
        let (ink, accent) = ink(focus, false);
        self.button(b, b"", focus, false);
        self.caption(x + 30, y, 40, b"<", 3, accent);
        self.caption(x + w - 30, y, 40, b">", 3, accent);
        let split = x + 60 + (w - 120) * 2 / 5;
        self.caption(
            (x + 60 + split) / 2,
            y,
            split - x - 60,
            f.dialog.label(row),
            3,
            ink,
        );
        self.caption(
            (split + x + w - 60) / 2,
            y,
            x + w - 60 - split,
            value,
            3,
            accent,
        );
        if picker {
            self.triangle(x + w - 81, y - 3, accent)
        }
    }
    fn aligned(
        &mut self,
        edge: i32,
        y: i32,
        s: &[u8],
        (scale, step): (i32, i32),
        right: bool,
        ink: u32,
    ) {
        let n = s.len() as i32;
        let width = (n * step - scale) / 2;
        self.text(
            if right { edge - width } else { edge + width },
            y,
            s,
            (scale, step, n),
            ink,
        )
    }
    fn replay_symbol(&mut self, x: i32, y: i32, mark: bool, ink: u32) {
        if mark {
            self.rect(x - 12, y - 15, 24, 21, ink);
            for i in 0..10 {
                self.rect(x - 12, y + 6 + i, 10 - i, 1, ink);
                self.rect(x + 2 + i, y + 6 + i, 10 - i, 1, ink)
            }
        } else {
            self.rect(x - 19, y - 15, 38, 30, ink);
            self.rect(x - 15, y - 11, 30, 22, INK);
            for i in -1..=1 {
                for side in [-1, 1] {
                    self.rect(x + 10 * i - 2, y + side * 13 - 1, 4, 2, INK)
                }
            }
            for i in 0..11 {
                self.rect(x - 4 + i, y - 7 + i * 2 / 3, 1, 15 - i * 4 / 3, ink)
            }
        }
    }
    fn card(&mut self, f: &Frame<'_>, v: &Replay<'_>, row: i32, b: Rect) {
        let card = &v.cards[row as usize];
        let mark = v.screen == Screen::Bookmarks;
        let focus = f.cursor.focus == row;
        let y = 2 * b.y + b.h;
        let (ink, accent) = ink(focus, false);
        self.button(b, b"", focus, false);
        if card.unavailable {
            self.caption(155, y, 40, b"!", 4, GOLD)
        } else {
            self.replay_symbol(155, y, mark || card.saved, accent)
        }
        self.rect(196, y - 21, 2, 42, if focus { LIT } else { LINE });
        self.aligned(220, y - 12, f.dialog.label(row), (3, 19), false, ink);
        self.aligned(220, y + 15, card.description, (2, 13), false, accent);
        if mark {
            let mut buffer = [0; 38];
            let excerpt: &[u8] = if card.tag.is_empty() {
                b"BOOKMARK"
            } else if card.tag.len() > 35 {
                join(&mut buffer, &[&card.tag[..35], b"..."])
            } else {
                card.tag
            };
            self.aligned(
                432,
                y,
                excerpt,
                (3, 18),
                false,
                if card.tag.is_empty() { accent } else { ink },
            )
        } else {
            self.aligned(1104, y - 12, card.date, (3, 18), true, ink);
            self.aligned(1104, y + 15, card.tag, (2, 13), true, accent)
        }
        self.caption(1138, y, 34, b">", 3, accent)
    }
    fn note(&mut self, v: &Replay<'_>, center: i32, step: i32) {
        let (lines, count) = note::wrap(v.note.unwrap_or_default());
        let edit = v.screen == Screen::Editor;
        if v.screen != Screen::Review {
            let half = 3 * step + 12;
            self.rect(108, center - half, 1064, 2 * half, LINE);
            self.rect(111, center - half + 3, 1058, 2 * half - 6, INK)
        }
        let mut caret = if edit { v.caret } else { -1 };
        let height = if edit { note::ROWS } else { count };
        let mut y = center - step * (height as i32 - 1) / 2;
        for (i, s) in lines[..count].iter().enumerate() {
            let len = s.len() as i32;
            self.aligned(154, y, s, (3, 18), false, ICE);
            if caret >= 0 && (caret < len || i == count - 1) {
                self.rect(151 + caret * 18, y - 13, 2, 26, GOLD)
            }
            caret -= len;
            y += step
        }
    }
    fn identity(&mut self, f: &Frame<'_>, v: &Replay<'_>) {
        let ready = v.screen == Screen::Recording;
        let [name, description, file, folder] = v.info;
        self.caption(
            640,
            if ready { 204 } else { 218 },
            1064,
            name,
            4,
            if ready { WATER } else { GOLD },
        );
        self.caption(
            640,
            if ready { 256 } else { 280 },
            1064,
            description,
            3,
            ICE,
        );
        self.caption(640, if ready { 310 } else { 406 }, 1064, file, 2, BLUE);
        if ready {
            let hint = v.status.unwrap_or(if f.cursor.focus == f.dialog.rows - 1 {
                b"CHECK THE FILE BEFORE DELETING IT."
            } else if f.cursor.focus == 1 {
                b"CHOOSE A MARK TO VIEW, PLAY OR ANNOTATE."
            } else {
                b"PAUSE WITH SPACE, ESC OR START TO ADD A BOOKMARK OR NOTE."
            });
            self.caption(
                640,
                698,
                1080,
                hint,
                3,
                if v.status.is_some() { GOLD } else { WATER },
            )
        } else {
            self.caption(640, 360, 1064, folder, 3, WATER);
            if v.screen == Screen::Delete {
                self.caption(
                    640,
                    540,
                    1064,
                    b"THIS FILE AND ALL ITS NOTES AND BOOKMARKS WILL BE LOST.",
                    3,
                    ICE,
                );
                self.caption(640, 608, 1064, b"THIS CANNOT BE UNDONE.", 4, GOLD)
            } else {
                self.caption(640, 570, 1064, b"THIS RECORDING CANNOT PLAY.", 3, GOLD)
            }
        }
    }
    fn review(&mut self, f: &Frame<'_>, v: &Replay<'_>) {
        let pos = v.progress.clamp(0, TRACK);
        let note = v.note.is_some();
        let y = v.track_y();
        let changes = f.cursor.changes;
        let pending = v.time_at.filter(|_| changes.preview >= 0);
        if !note {
            self.caption(640, 204, 1064, v.clock, 4, ICE)
        }
        self.rect(TRACK_LEFT, y, TRACK, 8, LINE);
        self.rect(TRACK_LEFT, y, pos, 8, WATER);
        for &mark in v.marks {
            self.rect(TRACK_LEFT - 2 + mark.clamp(0, TRACK), y - 3, 4, 14, ICE)
        }
        self.rect(
            TRACK_LEFT - 4 + pos,
            y - 7,
            8,
            22,
            if pending.is_some() { ICE } else { GOLD },
        );
        let mut hint = f.dialog.hint(f.cursor.focus);
        let (height, scale) = if note { (205, 2) } else { (316, 3) };
        if let Some(time_at) = pending {
            let x = TRACK_LEFT + changes.preview;
            self.rect(x - 5, y - 9, 10, 26, GOLD);
            for i in 0..5 {
                self.rect(x - 9 + 2 * i, y - 17 + 2 * i, 18 - 4 * i, 2, GOLD)
            }
            let time = time_at(changes.preview as u32);
            let seconds = (time / 300) as u32;
            let text = Text::<48>::new(format_args!(
                "JUMP TO {:02}:{:02}.{:02}",
                seconds / 60,
                seconds % 60,
                time % 300 / 3
            ));
            self.caption(640, height, 1064, text.as_c_str().to_bytes(), scale, GOLD);
            hint = if f.connected {
                b"START PAUSES DURING THE JUMP."
            } else if changes.keyboard {
                b"SHIFT + LEFT / RIGHT   FINE     ESC   PAUSE DURING JUMP"
            } else {
                b"ESC PAUSES DURING THE JUMP."
            };
        } else if let Some(status) = v.status {
            self.caption(640, height, 1064, status, scale, GOLD)
        }
        if note {
            self.note(v, 294, 27)
        }
        self.caption(640, 690, 1080, hint, 3, WATER);
        if let Some(warning) = v.warning {
            self.caption(640, 732, 1080, warning, 3, GOLD)
        }
    }
    pub(super) fn replay(&mut self, f: &Frame<'_>, v: &Replay<'_>) {
        let d = f.dialog;
        self.frame(
            d,
            if v.screen == Screen::Review && v.note.is_some() {
                3
            } else {
                2
            },
            false,
        );
        match v.screen {
            Screen::Library | Screen::Bookmarks => {
                if v.count == 0 {
                    self.caption(
                        640,
                        383,
                        1064,
                        b"CHOOSE A DIFFERENT GROUP WITH SHOW.",
                        3,
                        WATER,
                    )
                }
                if let Some(status) = v.status {
                    self.caption(640, 738, 1064, status, 2, GOLD)
                }
            }
            Screen::Empty => {
                self.replay_symbol(640, 295, false, WATER);
                if let Some(status) = v.status {
                    self.caption(640, 390, 1064, status, 3, GOLD)
                } else {
                    self.caption(
                        640,
                        390,
                        1064,
                        b"IN PREFERENCES, SET RECORD MATCHES TO ASK OR ALWAYS.",
                        3,
                        ICE,
                    );
                    self.caption(
                        640,
                        470,
                        1064,
                        b"OR COPY A MATCH FILE INTO OPENFCENGINE-REPLAYS.",
                        3,
                        WATER,
                    )
                }
            }
            Screen::Recording | Screen::Damaged | Screen::Delete => self.identity(f, v),
            Screen::Storage => {
                self.caption(640, 490, 1064, b"AUTO CLEANUP", 3, WATER);
                self.caption(
                    640,
                    544,
                    1064,
                    b"LIMITS APPLY TO NEW UNMARKED MATCHES ON ORIGINAL MAPS.",
                    3,
                    ICE,
                );
                self.caption(
                    640,
                    588,
                    1064,
                    b"THE OLDEST ARE DELETED AS YOU RECORD MORE.",
                    3,
                    ICE,
                );
                self.caption(
                    640,
                    632,
                    1064,
                    b"BOOKMARKS, CUSTOM MAPS AND SAVED COPIES STAY.",
                    3,
                    ICE,
                );
                self.caption(
                    640,
                    702,
                    1064,
                    b"USE KEEP THIS REPLAY TO PROTECT A MATCH.",
                    3,
                    WATER,
                )
            }
            Screen::Bookmark => {
                self.note(v, 304, 38);
                self.caption(640, 690, 1064, v.status.unwrap_or_default(), 3, WATER);
                if let Some(warning) = v.warning {
                    self.caption(640, 720, 1064, warning, 3, GOLD)
                }
            }
            Screen::Editor => {
                self.note(v, 370, 44);
                self.caption(
                    640,
                    588,
                    1064,
                    b"LEFT / RIGHT   MOVE CURSOR     BACKSPACE   ERASE",
                    3,
                    WATER,
                );
                if let Some(warning) = v.warning {
                    self.caption(640, 676, 1064, warning, 3, GOLD)
                }
            }
            Screen::Review => self.review(f, v),
        }
        self.rect(96, 756, 1088, 2, LINE);
        for row in 0..d.rows {
            let b = d.rect(row);
            if matches!(v.screen, Screen::Library | Screen::Bookmarks) && row < v.count {
                self.card(f, v, row, b);
                continue;
            }
            if let Some(value) = d.value(row) {
                self.replay_setting(
                    f,
                    row,
                    b,
                    value,
                    v.screen == Screen::Review || row == v.count,
                );
                continue;
            }
            let focus = f.cursor.focus == row && !(v.has_track() && f.cursor.changes.keyboard);
            let danger = v.screen == Screen::Delete && row == 0
                || matches!(v.screen, Screen::Recording | Screen::Damaged) && row == d.rows - 1;
            self.button(
                b,
                if danger { b"" } else { d.label(row) },
                focus,
                !d.enabled(row),
            );
            if danger {
                self.caption(
                    2 * b.x + b.w,
                    2 * b.y + b.h,
                    2 * b.w - 36,
                    d.label(row),
                    3,
                    if focus { CREAM } else { 0xffff8172 },
                )
            }
            if v.screen == Screen::Storage && row == v.selected {
                self.check(2 * b.x + 32, 2 * b.y + b.h)
            }
        }
        self.caption(640, 886, 1076, footer(f, v), 2, BLUE)
    }
}
