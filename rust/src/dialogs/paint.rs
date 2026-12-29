//! All drawing uses the 1280×960 design grid. The renderer scales the
//! edges of each primitive once and caches the static metal frame.
use super::{navigation::Cursor, *};
use crate::panel::Text;
mod comparison;
pub use comparison::Image;
mod controls;
mod network;
mod replay;
mod settings;

const ICE: u32 = 0xffddecff;
const WATER: u32 = 0xff8adfff;
const BLUE: u32 = 0xff76baff;
const LINE: u32 = 0xff245eae;
const INK: u32 = 0xff02091e;
const GOLD: u32 = 0xffffbf37;
const CREAM: u32 = 0xffffefb8;
const LIT: u32 = 0xff663203;

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Border {
    Standard(i32),
    Guide,
    Controller,
}

pub trait Canvas {
    fn fill(&mut self, box_: Rect, ink: u32);
    fn letters(&mut self, origin: (i32, i32), text: &[u8], size: i32, step: i32, ink: u32);
    fn border(&mut self, design: Border);
}

pub struct Paint<'a, C>(pub &'a mut C);
pub struct Frame<'a> {
    pub dialog: &'a Dialog<'a>,
    pub cursor: &'a Cursor,
    pub connected: bool,
    pub build: &'a [u8],
}

impl<C: Canvas> Paint<'_, C> {
    fn monitor(&mut self, x: i32, y: i32, ink: u32) {
        self.rect(x - 25, y - 19, 50, 33, ink);
        self.rect(x - 21, y - 15, 42, 25, INK);
        self.rect(x - 4, y + 14, 8, 4, ink);
        self.rect(x - 15, y + 18, 30, 4, ink)
    }

    fn rect(&mut self, x: i32, y: i32, w: i32, h: i32, color: u32) {
        self.0.fill(Rect::new(x, y, w, h), color)
    }
    fn text(&mut self, x: i32, y: i32, s: &[u8], (scale, step, max): (i32, i32, i32), color: u32) {
        let n = (s.len() as i32).min(max).max(0);
        let origin = (x - (n * step - scale) / 2, y - 7 * scale / 2);
        self.0.letters(origin, &s[..n as usize], scale, step, color);
    }
    fn caption(&mut self, x: i32, y: i32, width: i32, s: &[u8], mut size: i32, ink: u32) {
        let n = s.len() as i32;
        if n == 0 {
            return;
        }
        while size > 2 && n * 6 * size > width {
            size -= 1
        }
        let step = (width / n).clamp(size * 6, size * 6 + 1);
        self.text(x, y, s, (size, step, width / step), ink);
    }
    fn button(&mut self, b: Rect, name: &[u8], focus: bool, disabled: bool) {
        let (x, y, w, h) = (2 * b.x, 2 * b.y, 2 * b.w, 2 * b.h);
        let (line, fill, glow, ink) = if disabled {
            (0xff263759, 0xff08112a, 0, 0xff65789e)
        } else if focus {
            (GOLD, 0xff271200, 0x050300, CREAM)
        } else {
            (0xff2788ee, 0xff010822, 0x000106, ICE)
        };
        for i in 0..h {
            let edge = i.min(h - i - 1);
            let d = (12 - edge).max(0);
            self.rect(x + d, y + i, w - d * 2, 1, line);
            let t = 27 - i * 56 / h;
            if edge >= 2 {
                self.rect(
                    x + d + 2,
                    y + i,
                    w - d * 2 - 4,
                    1,
                    fill + glow * ((t * t / 32) as u32),
                )
            }
        }
        self.caption(x + w / 2, y + h / 2, w - 36, name, 3, ink)
    }
    fn rounded(&mut self, cx: i32, cy: i32, w: i32, h: i32, r: i32, ink: u32) {
        for j in 0..h {
            let d = (r - j.min(h - j - 1) - 1).max(0);
            let cut = r - (r * r - d * d).isqrt();
            self.rect(cx - w / 2 + cut, cy - h / 2 + j, w - 2 * cut, 1, ink)
        }
    }
    fn disk(&mut self, cx: i32, cy: i32, r: i32, ink: u32) {
        self.rounded(cx, cy, 2 * r, 2 * r, r, ink)
    }
    fn frame(&mut self, d: &Dialog<'_>, subtitle: i32, pad: bool) {
        self.0.border(if pad {
            Border::Controller
        } else {
            Border::Guide
        });
        self.caption(640, 72, 546, d.title, 4, WATER);
        self.caption(640, 116, 1082, d.body, subtitle, ICE)
    }
    pub fn decorate(&mut self, design: Border) {
        let stripe = |y| if y & 3 == 0 { 0xff0a1940 } else { 0xff071333 };
        let Border::Standard(top) = design else {
            for y in 30..930 {
                let d = (y - 30).min(929 - y);
                let cut = (27 - d).max(0);
                let color = if d < 3 {
                    0xff4b9aff
                } else if d < 7 {
                    0xff103780
                } else {
                    stripe(y)
                };
                self.rect(60 + cut, y, 1160 - 2 * cut, 1, color)
            }
            for i in 0..5 {
                self.rect(96 + 13 * i, 62, 8, 20, 0xff207de9 + i as u32 * 0x010b01)
            }
            self.rect(171, 71, 186, 2, 0xff207de9);
            self.rect(923, 71, 256, 2, 0xff207de9);
            self.rect(96, 143, 1088, 2, LINE);
            if design == Border::Controller {
                self.shell()
            }
            return;
        };
        let bottom = 960 - top * 2;
        for y in top * 2..bottom {
            let d = (y - top * 2).min(bottom - y - 1);
            let inset = (24 - d).max(0);
            self.rect(
                198 + inset,
                y,
                884 - 2 * inset,
                1,
                if d < 2 { 0xff4b9aff } else { 0xff103780 },
            );
            if d >= 5 {
                self.rect(203 + inset, y, 874 - 2 * inset, 1, stripe(y))
            }
        }
        for i in 0..5 {
            self.rect(
                232 + 13 * i,
                top * 2 + 32,
                8,
                20,
                0xff207de9 + i as u32 * 0x010b01,
            )
        }
        self.rect(306, top * 2 + 41, 94, 2, 0xff207de9);
        self.rect(880, top * 2 + 41, 168, 2, 0xff207de9)
    }
    fn check(&mut self, x: i32, y: i32) {
        for i in 0..4 {
            self.rect(x + 3 * i, y - 2 + 3 * i, 4, 4, GOLD)
        }
        for i in 1..=6 {
            self.rect(x + 9 + 3 * i, y + 7 - 3 * i, 4, 4, GOLD)
        }
    }
    pub(crate) fn row(&mut self, f: &Frame<'_>, row: i32) {
        let d = f.dialog;
        let l = f.cursor.layout;
        let y = 2 * (l.row_y + l.step * row);
        let (line, fill, glow, ink) = if !d.enabled(row) {
            (0xff263759, 0xff08112a, 0, 0xff65789e)
        } else if f.cursor.focus == row {
            (0xfffebf13, 0xff291800, 0x040300, CREAM)
        } else {
            (0xff137aff, 0xff010925, 0x000106, 0xffd2e3ff)
        };
        let half = 2 * l.radius;
        for j in -half..=half {
            let dist = j.abs();
            let cut = (dist - 13).max(0);
            self.rect(300 + cut, y + j, 680 - 2 * cut, 1, line);
            if dist <= half - 2 {
                self.rect(
                    302 + cut,
                    y + j,
                    676 - 2 * cut,
                    1,
                    fill + glow * ((dist * dist / 26) as u32),
                )
            }
        }
        let name = d.label(row);
        if let Some(value) = d.value(row) {
            let c = l.columns;
            self.text(c.name, y, name, (3, c.step, c.names), ink);
            self.text(c.left, y, b"<", (3, c.step, 1), ink);
            self.text(c.center, y, value, (3, c.step, c.cells), ink);
            self.text(c.right, y, b">", (3, c.step, 1), ink)
        } else {
            self.text(
                640,
                y,
                name,
                (3, if name.len() > 32 { 18 } else { 20 }, 36),
                ink,
            );
            if matches!(d.page,Page::Picker(saved) if saved==row) {
                self.check(326, y)
            }
        }
    }
    fn standard(&mut self, f: &Frame<'_>) {
        let d = f.dialog;
        let l = f.cursor.layout;
        self.0.border(Border::Standard(l.top));
        self.text(640, 2 * (l.top + 21), d.title, (3, 22, 21), WATER);
        for (i, line) in d
            .body
            .split(|&v| v == b'\n')
            .take(l.lines as usize)
            .enumerate()
        {
            let heading = line.strip_prefix(&[1]);
            let gold = heading.is_some()
                || line.starts_with(b"RESTART REQUIRED")
                || line.starts_with(b"MSAA NEEDS HD")
                || line.starts_with(b"QUIT THE GAME");
            self.text(
                640,
                2 * (l.top + 48 + 20 * i as i32),
                heading.unwrap_or(line),
                (2, 15, 55),
                if gold { 0xfffebf13 } else { 0xffc7d8f6 },
            );
        }
        if d.hints.is_some() {
            self.text(
                640,
                2 * (l.top + 48 + 20 * l.lines),
                d.hint(f.cursor.focus),
                (2, 15, 55),
                WATER,
            )
        }
        for row in 0..d.rows {
            self.row(f, row)
        }
        let footer: &[u8] = match (f.connected, d.rows == 1) {
            (true, true) => b"ENTER / A   OK      ESC / B   BACK",
            (true, false) => b"ARROWS / D-PAD    ENTER / A   SELECT    ESC / B   BACK",
            (false, true) => b"ENTER OR ESC   BACK",
            (false, false) => b"ARROWS   MOVE     ENTER   SELECT     ESC   BACK",
        };
        self.text(640, 2 * (480 - l.top - 17), footer, (2, 14, 55), 0xff75b9ff)
    }
    fn guide(&mut self, f: &Frame<'_>) {
        let d = f.dialog;
        self.frame(d, 3, false);
        for i in 0..d.rows {
            self.button(d.rect(i), d.label(i), i == f.cursor.focus, false)
        }
        self.rect(430, 169, 2, 665, LINE);
        let mut line = |y, s: &[u8], scale, step, max, ink| {
            let n = (s.len() as i32).min(max);
            self.text(460 + (n * step - scale) / 2, y, s, (scale, step, n), ink)
        };
        let page = &guide::TOPICS[f.cursor.topic as usize];
        for (i, section) in page.notes.iter().enumerate() {
            let y = 192 + 224 * i as i32;
            line(y, section.title, 3, 19, 37, GOLD);
            for (j, text) in section.lines.iter().enumerate() {
                line(y + 46 + 39 * j as i32, text, 2, 15, 48, ICE)
            }
        }
        self.rect(96, 858, 1088, 2, LINE);
        let footer: &[u8] = if f.cursor.focus == d.rows - 1 {
            b"ENTER / A   BACK TO HELP    ESC / B   BACK"
        } else if f.connected {
            b"D-PAD   MOVE     A   NEXT     B   BACK"
        } else {
            b"ARROWS   MOVE    ENTER   NEXT    ESC   BACK"
        };
        self.caption(365, 892, 540, footer, 2, BLUE);
        self.caption(927, 892, 508, f.build, 2, WATER)
    }
    pub fn draw(&mut self, f: &Frame<'_>) {
        match &f.dialog.page {
            Page::Message | Page::Rows | Page::Picker(_) => self.standard(f),
            Page::Guide => self.guide(f),
            Page::Control(v) => self.controls(f, v),
            Page::Home(status) => self.preferences(f, status),
            Page::Network => self.network(f, None),
            Page::Join(ip) => self.network(f, Some(ip)),
            Page::Keypad(ip) => self.network(f, Some(ip)),
            Page::Lobby(room) => self.lobby(f, room),
            Page::Results => self.results(f),
            Page::Display(v) => self.display(f, v),
            Page::Audio(steps) => self.audio(f, steps),
            Page::Camera(cycle) => self.camera(f, *cycle),
            Page::Replay(v) => self.replay(f, v),
        }
    }
}
fn ink(focus: bool, disabled: bool) -> (u32, u32) {
    if disabled {
        (0xff65789e, 0xff65789e)
    } else if focus {
        (CREAM, GOLD)
    } else {
        (ICE, WATER)
    }
}
fn join<'a>(buffer: &'a mut [u8], parts: &[&[u8]]) -> &'a [u8] {
    let mut at = 0;
    for part in parts {
        let n = part.len().min(buffer.len() - at);
        buffer[at..at + n].copy_from_slice(&part[..n]);
        at += n
    }
    &buffer[..at]
}
