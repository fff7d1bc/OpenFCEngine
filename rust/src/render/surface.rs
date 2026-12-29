//! Top-down software surfaces. A row is measured in bytes and may end
//! with alignment padding. Clip source and destination together so their
//! pixels keep the same displacement on all four sides.
use crate::records::Records;
#[cfg(test)]
mod tests;

pub(crate) const MAX_EDGE: i32 = 8192;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct Layout {
    pub width: i32,
    pub height: i32,
    pub pitch: u32,
}

impl Layout {
    pub fn new(width: i32, height: i32) -> Option<Self> {
        if !(1..=MAX_EDGE).contains(&width) || !(1..=MAX_EDGE).contains(&height) {
            return None;
        }
        let pitch = (2 * width as u32 + 3) & !3;
        Some(Self {
            width,
            height,
            pitch,
        })
    }
    pub fn bytes(self) -> u32 {
        self.pitch * self.height as u32
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct Surface {
    pub base: u32,
    pub layout: Layout,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct Rect {
    pub x: i32,
    pub y: i32,
    pub width: i32,
    pub height: i32,
}

/// Work in signed 64 bits, including negation of the smallest coordinate.
fn clip(from: i32, to: i32, length: i32, input: i32, output: i32) -> Option<(u32, u32, u32)> {
    let (a, b) = (i64::from(from), i64::from(to));
    let lo = 0.max(-a).max(-b);
    let hi = i64::from(length)
        .min(i64::from(input) - a)
        .min(i64::from(output) - b);
    if hi <= lo {
        return None;
    }
    Some(((a + lo) as u32, (b + lo) as u32, (hi - lo) as u32))
}

impl Surface {
    pub fn row(self, y: u32) -> u32 {
        self.base + y * self.layout.pitch
    }

    pub fn fill(self, r: Records<'_>, colour: u16) {
        let Layout {
            width,
            height,
            pitch,
        } = self.layout;
        let bytes = 2 * width as u32;
        if colour == 0 && pitch == bytes {
            r.clear(self.base, self.layout.bytes() as usize);
            return;
        }
        // Paint one row and repeat only its visible bytes.
        for x in 0..width as u32 {
            r.set_u16(self.base + 2 * x, colour);
        }
        for y in 1..height as u32 {
            r.copy(self.base, self.row(y), bytes as usize);
        }
    }

    pub fn copy(self, r: Records<'_>, x: i32, y: i32, source: Self, area: Rect) {
        let Some((sx, dx, w)) = clip(
            area.x,
            x,
            area.width,
            source.layout.width,
            self.layout.width,
        ) else {
            return;
        };
        let Some((sy, dy, h)) = clip(
            area.y,
            y,
            area.height,
            source.layout.height,
            self.layout.height,
        ) else {
            return;
        };
        // Moving part of a surface down must start at the last row.
        // Records::copy already handles overlap within each row.
        let reverse = source.base == self.base && dy > sy;
        for i in 0..h {
            let offset = if reverse { h - 1 - i } else { i };
            r.copy(
                source.row(sy + offset) + 2 * sx,
                self.row(dy + offset) + 2 * dx,
                (2 * w) as usize,
            );
        }
    }
}

/// Front, back and menu pictures all belong to the desktop heap, outside
/// the mission pools. A menu image owns its surface until the atlas closes.
pub(crate) trait Storage {
    fn allocate(&self, bytes: u32) -> u32;
    fn release(&self, base: u32);
}
