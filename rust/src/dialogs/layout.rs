//! Hit testing and paint share the same 640×480 row boxes. Only text,
//! thin lines and the seek bar use the half-unit grid.
use super::*;
use crate::render::output::{ORIGINAL, Pixels};

#[derive(Default, Clone, Copy)]
pub struct Columns {
    pub step: i32,
    pub names: i32,
    pub cells: i32,
    pub name: i32,
    pub left: i32,
    pub center: i32,
    pub right: i32,
}
impl Columns {
    fn new(d: &Dialog<'_>) -> Self {
        if !d.has_values() {
            return Self::default();
        }
        let longest = (0..d.rows)
            .filter(|&i| d.value(i).is_some())
            .map(|i| d.label(i).len())
            .max()
            .unwrap_or_default();
        let names = longest.min(17) as i32;
        let cells = d.cells.clamp(1, 14);
        let total = names + cells + 5;
        let step = if total <= 32 { 20 } else { 18 };
        let right = 640 + (total - 1) * step / 2;
        let left = right - (cells + 3) * step;
        Self {
            step,
            names,
            cells,
            name: left - (names + 3) * step / 2,
            left,
            center: (left + right) / 2,
            right,
        }
    }
}
#[derive(Clone, Copy)]
pub struct Layout {
    pub top: i32,
    pub lines: i32,
    pub step: i32,
    pub row_y: i32,
    pub radius: i32,
    pub columns: Columns,
}
impl Layout {
    pub fn new(d: &Dialog<'_>) -> Option<Self> {
        if !(1..=MAX_ROWS as i32).contains(&d.rows) {
            return None;
        }
        let lines = d.body.split(|&v| v == b'\n').count() as i32;
        let extra = 20 * (lines - 1 + i32::from(d.hints.is_some()));
        let step = if d.has_values() {
            32.min((460 - 94 - extra) / d.rows)
        } else {
            32
        };
        let height = 94 + step * d.rows + extra;
        if !d.custom() && (step < 23 || height > 460) {
            return None;
        }
        let top = 240 - height / 2;
        Some(Self {
            top,
            lines,
            step,
            row_y: top + 78 + extra,
            radius: 12.min((step - 3) / 2),
            columns: Columns::new(d),
        })
    }
    pub fn hit(&self, d: &Dialog<'_>, x: f64, y: f64) -> i32 {
        if let Some(replay) = d.replay()
            && replay.has_track()
            && (f64::from(TRACK_LEFT - 12)..=f64::from(TRACK_LEFT + TRACK + 12)).contains(&(2. * x))
            && (2. * y - f64::from(replay.track_y() + 4)).abs() <= 22.
        {
            return SEEK;
        }
        (0..d.rows)
            .find(|&row| {
                d.enabled(row)
                    && if d.custom() {
                        d.rect(row).contains(x, y)
                    } else {
                        (150.0..490.0).contains(&x)
                            && (y - f64::from(self.row_y + self.step * row)).abs()
                                <= f64::from(self.radius)
                    }
            })
            .unwrap_or(-1)
    }
    fn previous(&self, d: &Dialog<'_>, row: i32, x: f64) -> bool {
        if d.has_values() && !matches!(d.page, Page::Rows) {
            return false;
        }
        if d.value(row).is_some() {
            return (2. * x - f64::from(self.columns.left)).abs() < 24.;
        }
        if row < 2 && d.controls().is_some_and(|c| c.page == Control::Sticks) {
            return (x - f64::from(d.rect(row).x + 23)).abs() < 16.;
        }
        let label = d.label(row);
        label.first() == Some(&b'<')
            && (x - f64::from(320 - 5 * (label.len() as i32 - 1))).abs() < 16.
    }
    pub fn direction(&self, d: &Dialog<'_>, row: i32, x: f64) -> i32 {
        if matches!(d.page, Page::Audio(_)) && row < 3 {
            if (x - f64::from(SLIDER_LEFT - 17)).abs() < 12. {
                return -1;
            }
            return i32::from((x - f64::from(SLIDER_RIGHT + 17)).abs() < 12.);
        }
        if d.replay().is_some() && d.value(row).is_some() {
            let b = d.rect(row);
            if x < f64::from(b.x + 30) {
                return -1;
            }
            return i32::from(x >= f64::from(b.x + b.w - 30));
        }
        if self.previous(d, row, x) { -1 } else { 1 }
    }
}
pub fn slider(x: f64) -> i32 {
    let t = (x - f64::from(SLIDER_LEFT)) * f64::from(STEPS) / f64::from(SLIDER_RIGHT - SLIDER_LEFT);
    ((t + 0.5) as i32).clamp(0, STEPS)
}
pub fn position(x: f64) -> i32 {
    ((2. * x) as i32).saturating_sub(TRACK_LEFT).clamp(0, TRACK)
}

pub fn fit(output: Pixels) -> Rect {
    let size = ORIGINAL.fit(output.w, output.h);
    Rect::new(
        (output.w - size.w) / 2,
        (output.h - size.h) / 2,
        size.w,
        size.h,
    )
}
/// Invert the rounded output edges. Ties at a half pixel stay with the
/// preceding cell. Return an out-of-range index on either black bar.
pub fn cell(point: f64, window: i32, output: i32, origin: i32, extent: i32, units: i32) -> i32 {
    if point < 0. || window <= 0 || extent <= 0 {
        return -1;
    }
    let pixel = (point * f64::from(output) / f64::from(window)) as i32 - origin;
    if pixel < 0 {
        return -1;
    }
    if pixel >= extent {
        return units;
    }
    (((2 * i64::from(pixel) + 1) * i64::from(units) - 1) / (2 * i64::from(extent))) as i32
}
pub fn pointer(window: Pixels, output: Pixels, x: f32, y: f32) -> (f64, f64) {
    let dst = fit(output);
    (
        0.5 * f64::from(cell(x.into(), window.w, output.w, dst.x, dst.w, 1280)),
        0.5 * f64::from(cell(y.into(), window.h, output.h, dst.y, dst.h, 960)),
    )
}

pub fn controls(page: Control, row: i32) -> Rect {
    match page {
        Control::Remap if row == REMAP_BACK => Rect::new(181, 402, 278, 26),
        Control::Remap if row >= UNMAP => Rect::new(464, 82 + 32 * (row - UNMAP), 116, 26),
        Control::Remap => Rect::new(60, 82 + 32 * row, 394, 26),
        Control::Home => Rect::new(
            if row & 1 == 1 { 330 } else { 54 },
            288 + 34 * (row / 2),
            256,
            28,
        ),
        Control::Sticks if row < 2 => Rect::new(127, 291 + 36 * row, 386, 28),
        _ => {
            let y = match page {
                Control::Preset => 310 + 36 * row,
                Control::Pause => 349 + 36 * row,
                _ => 407,
            };
            Rect::new(182, y - 14, 276, 28)
        }
    }
}
fn camera(row: i32) -> Rect {
    match row {
        0 => Rect::new(44, 110, 258, 36),
        1 => Rect::new(44, 154, 258, 48),
        2 => Rect::new(44, 210, 258, 36),
        _ if row < CAMERA_RESET => Rect::new(312, 110 + 34 * (row - CAMERA_CYCLE), 284, 28),
        _ => Rect::new(if row == CAMERA_RESET { 44 } else { 326 }, 403, 270, 28),
    }
}
fn display(v: &Display<'_>, rows: i32, row: i32) -> Rect {
    if v.descriptions.is_none() && row >= rows - 2 {
        return Rect::new(if row == rows - 1 { 326 } else { 44 }, 403, 270, 28);
    }
    if row == rows - 1 {
        return Rect::new(182, 403, 276, 28);
    }
    let spacing = if v.descriptions.is_some() { 53 } else { 37 };
    if row < v.first_hd {
        Rect::new(44, 110 + spacing * row, 242, 28)
    } else {
        Rect::new(296, 110 + spacing * (row - v.first_hd), 300, 28)
    }
}
fn replay(v: &Replay<'_>, rows: i32, row: i32) -> Rect {
    let pair = |right: bool, y| Rect::new(if right { 328 } else { 54 }, y, 258, 30);
    let back = Rect::new(182, 390, 276, 30);
    match v.screen {
        Screen::Library | Screen::Bookmarks if row < v.count => {
            Rect::new(54, 82 + 38 * row, 532, 34)
        }
        Screen::Bookmarks if row == rows - 1 => back,
        Screen::Bookmarks => pair(row != v.count || !v.previous, 324),
        Screen::Library if row >= rows - 2 => pair(row == rows - 1, 390),
        Screen::Library if row == v.count => {
            Rect::new(if rows == row + 3 { 164 } else { 54 }, 324, 312, 30)
        }
        Screen::Library => Rect::new(382, 324, 204, 30),
        Screen::Empty => pair(row == 0, 390),
        Screen::Recording if row < rows - 2 => Rect::new(126, 185 + 45 * row, 388, 36),
        // A second click on Delete should land on Cancel.
        Screen::Recording => pair(row == rows - 1, 390),
        Screen::Damaged | Screen::Delete | Screen::Editor => pair(row != 0, 390),
        Screen::Storage if row == 3 => back,
        Screen::Storage => Rect::new(126, 98 + 44 * row, 388, 36),
        Screen::Bookmark if row == 2 => back,
        Screen::Bookmark => Rect::new(126, 236 + 45 * row, 388, 36),
        Screen::Review => match row {
            RESUME => Rect::new(126, 190, 388, 30),
            8 => back,
            5.. => Rect::new(54 + 182 * (row - 5), 298, 168, 30),
            _ => pair(row & 1 == 0, 228 + 35 * ((row - 1) / 2)),
        },
    }
}
impl Lobby<'_> {
    pub fn weapon(&self, pilot: usize, slot: i32) -> Rect {
        Rect::new(if pilot == 0 { 44 } else { 360 }, 196 + slot * 39, 236, 32)
    }

    fn rect(&self, rows: i32, row: i32) -> Rect {
        match row {
            0 => Rect::new(44, 84, 292, 40),
            1 => Rect::new(346, 84, 250, 40),
            2..=4 => self.weapon(self.pilot, row - 2),
            _ if row == rows - 1 => Rect::new(420, 379, 176, 32),
            _ if row == rows - 2 => Rect::new(44, 379, 364, 32),
            _ => Rect::new(121, 314, 398, 26),
        }
    }
}

impl Dialog<'_> {
    pub fn rect(&self, row: i32) -> Rect {
        match &self.page {
            Page::Network if row < 2 => Rect::new(66, 131 + 77 * row, 508, 62),
            Page::Network => Rect::new(182, 365, 276, 32),
            Page::Join(_) => Rect::new(154, 233 + 50 * row, 332, 36),
            Page::Keypad(_) => Rect::new(82 + 120 * (row % 4), 211 + 49 * (row / 4), 114, 39),
            Page::Lobby(v) => v.rect(self.rows, row),
            Page::Results => {
                let start = 320 - (self.rows * 204 - 6) / 2;
                Rect::new(start + row * 204, 417, 198, 34)
            }
            Page::Home(_) => match row {
                0..5 => Rect::new(66, 84 + 46 * row, 508, 40),
                5 => Rect::new(182, 314, 276, 28),
                _ => Rect::new(if row == 6 { 98 } else { 328 }, 391, 214, 28),
            },
            Page::Audio(_) => match row {
                4 => Rect::new(182, 391, 276, 28),
                3 => Rect::new(118, 303, 404, 28),
                _ => Rect::new(70, 89 + 68 * row, 500, 57),
            },
            Page::Display(v) => display(v, self.rows, row),
            Page::Camera(_) => camera(row),
            Page::Control(v) => controls(v.page, row),
            Page::Replay(v) => replay(v, self.rows, row),
            Page::Guide => Rect::new(
                46,
                84 + 30 * row + if row == self.rows - 1 { 8 } else { 0 },
                156,
                26,
            ),
            _ => Rect::default(),
        }
    }
}
impl Replay<'_> {
    pub fn paged(&self, rows: i32) -> bool {
        match self.screen {
            Screen::Library => rows > self.count + 3,
            Screen::Bookmarks => rows > self.count + 1,
            _ => false,
        }
    }
}
