//! Producers write lines and polygons in quarter pixels, but boxes,
//! sprites and viewport commands in whole pixels. Rejected packets keep
//! their original coordinates, style and palette.
use super::material::TEXTURED;
use crate::{
    records::Records,
    render::packet::{BLEND, COMMAND, FORMAT, PALETTE, PIXELS, Packet, SLOT},
};

#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub(super) struct Corner {
    pub x: i16,
    pub y: i16,
    pub u: u8,
    pub v: u8,
    pub level: u8,
    pub rgb: [u8; 3],
}
impl Corner {
    pub fn luma(self) -> u8 {
        let [r, g, b] = self.rgb.map(u32::from);
        ((5 * (r + b) + 6 * g) >> 4) as u8
    }
}

#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub(super) struct Command {
    pub style: u8,
    pub format: u8,
    pub blend: u8,
    pub slot: u8,
    pub palette: u32,
    pub pixels: u32,
    pub corners: [Corner; 4],
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub(super) struct Bounds {
    pub first: usize,
    pub count: usize,
    pub top: i32,
    pub bottom: i32,
}

impl Bounds {
    pub fn measure(vertices: &[Corner]) -> (Self, i32, i32) {
        let mut left = i32::from(vertices[0].x);
        let mut right = left;
        let mut top = i32::from(vertices[0].y);
        let mut bottom = top;
        let mut first = 0;
        for (i, p) in vertices.iter().enumerate().skip(1) {
            left = left.min(i32::from(p.x));
            right = right.max(i32::from(p.x));
            if i32::from(p.y) < top {
                top = i32::from(p.y);
                first = i;
            }
            bottom = bottom.max(i32::from(p.y));
        }
        (
            Self {
                first,
                count: vertices.len(),
                top,
                bottom,
            },
            left,
            right,
        )
    }
}

pub(super) fn scale(value: i16, mode: u32) -> i32 {
    let v = i32::from(value);
    match mode {
        0 => v >> 1,
        1 => (v + (v >> 2)) >> 1,
        2 => v - (v >> 2),
        3 => 4 * v / 5,
        5 => v + (v >> 2),
        6 => v + (v >> 1),
        7 => 8 * v / 5,
        8 => 2 * v - (v >> 2),
        9 => 2 * v,
        _ => v,
    }
}

/// A shift rounds negative coordinates down. An explicit division
/// truncates towards zero. Some fractional modes need both operations.
pub(super) fn project(v: i32, mode: u32) -> i32 {
    match mode {
        0 => v >> 3,
        1 => (v + (v >> 2)) >> 3,
        2 => (v - (v >> 2)) >> 2,
        3 => v / 5,
        4 => v >> 2,
        5 => (v + (v >> 2)) >> 2,
        6 => (v + (v >> 1)) >> 2,
        7 => 2 * v / 5,
        8 => v / 2 - (v >> 4),
        9 => v >> 1,
        _ => v,
    }
}

fn sprite_size(value: u8, mode: u32) -> i32 {
    let n = i32::from(value);
    match mode {
        1 => (2 * n + n / 2) / 2,
        2 => n + n / 2,
        3 => 8 * n / 5,
        4 => 2 * n,
        5 => 2 * n + n / 2,
        6 => 3 * n,
        7 => 16 * n / 5,
        8 => 3 * n + n / 2,
        9 => 4 * n,
        _ => n,
    }
}

impl Command {
    /// Short bucket nodes only have a link and command byte. Read the
    /// remaining fields only for full packets, which may be unaligned.
    pub fn read(r: Records<'_>, p: Packet) -> Option<Self> {
        let style = r.u8(p.0 + COMMAND);
        if style == 0 {
            return None;
        }
        Some(Self {
            style,
            format: r.u8(p.0 + FORMAT),
            blend: r.u8(p.0 + BLEND),
            slot: r.u8(p.0 + SLOT),
            palette: r.u32(p.0 + PALETTE),
            pixels: r.u32(p.0 + PIXELS),
            corners: core::array::from_fn(|i| {
                let i = i as u32;
                let [u, v] = r.u16(p.uv(i)).to_le_bytes();
                let [level, red, green, blue] = r.u32(p.colour(i)).to_le_bytes();
                Corner {
                    x: r.u16(p.xy(i)) as i16,
                    y: r.u16(p.xy(i) + 2) as i16,
                    u,
                    v,
                    level,
                    rgb: [red, green, blue],
                }
            }),
        })
    }

    pub fn write_back(&self, r: Records<'_>, p: Packet) {
        r.set_u8(p.0 + COMMAND, self.style);
        r.set_u32(p.0 + PALETTE, self.palette);
        for (i, v) in self.corners.iter().enumerate() {
            let i = i as u32;
            r.set_u16(p.xy(i), v.x as u16);
            r.set_u16(p.xy(i) + 2, v.y as u16);
            r.set_u16(p.uv(i), u16::from_le_bytes([v.u, v.v]));
            r.set_u8(p.colour(i), v.level);
        }
    }

    fn sprite(&mut self, mode: u32, height: i32) -> Bounds {
        let [a, b, ..] = self.corners;
        let (x, y, w, h) = if self.style & 7 == 5 {
            (
                scale(a.x, mode),
                scale(a.y, mode),
                sprite_size(b.u, mode),
                sprite_size(b.v, mode),
            )
        } else {
            (
                i32::from(a.x),
                i32::from(a.y),
                i32::from(b.u),
                i32::from(b.v),
            )
        };
        // UVs wrap at the original size even on a scaled sprite.
        for (i, v) in self.corners.iter_mut().enumerate() {
            let right = i == 1 || i == 2;
            let lower = i >= 2;
            v.x = if right { x + w } else { x } as i16;
            v.y = if lower { y + h } else { y } as i16;
            v.u = if right { a.u.wrapping_add(b.u) } else { a.u };
            v.v = if lower { a.v.wrapping_add(b.v) } else { a.v };
        }
        Bounds {
            first: 0,
            count: 4,
            top: y,
            bottom: (y + h).min(height),
        }
    }

    fn vertices(&mut self, count: usize, mode: u32) -> Option<Bounds> {
        const RIGHT: i32 = 640 * 4;
        const BOTTOM: i32 = 480 * 4;
        let vertices = &mut self.corners[..count];
        let (mut b, left, right) = Bounds::measure(vertices);
        if b.bottom < 0 || b.top >= BOTTOM || right < 0 || left >= RIGHT {
            return None;
        }
        if count > 2 {
            if b.top >= b.bottom || left >= right {
                return None;
            }
            b.bottom = b.bottom.min(BOTTOM);
            if b.bottom - b.top >= 3999 || right - left >= 3999 {
                return None;
            }
        }
        if mode <= 9 {
            b.top = project(b.top, mode);
            b.bottom = project(b.bottom, mode);
            if count >= 2 && (b.top >= b.bottom || project(left, mode) >= project(right, mode)) {
                return None;
            }
            for v in vertices {
                v.x = project(i32::from(v.x), mode) as i16;
                v.y = project(i32::from(v.y), mode) as i16;
            }
        }
        Some(b)
    }

    pub fn prepare(&mut self, mode: u32, desaturate: bool, height: i32) -> Option<Bounds> {
        let kind = self.style & 7;
        let level = self.style & 0x70;
        let mut bounds = match kind {
            1..=4 => self.vertices(kind as usize, mode)?,
            _ => Bounds::default(),
        };
        if level == 0x20 {
            self.palette = self
                .palette
                .wrapping_add(512 * u32::from(self.corners[0].level >> 2));
        }
        if self.style & TEXTURED != 0 {
            if matches!(kind, 5 | 6) {
                bounds = self.sprite(mode, height);
            } else if desaturate && kind < 5 {
                // A fixed bank is centred on level 32. A shaded texture
                // instead starts at bank zero and carries four intensities.
                match level {
                    0x30 => {
                        let a = &mut self.corners[0];
                        a.level = a.luma();
                        self.style = (self.style & 0xaf) | 0x20;
                        self.palette = self
                            .palette
                            .wrapping_sub(16384)
                            .wrapping_add(512 * u32::from(a.level >> 2));
                    }
                    0x50 => {
                        for v in &mut self.corners {
                            v.level = v.luma();
                        }
                        self.style = (self.style & 0xcf) | 0x40;
                        self.palette = self.palette.wrapping_sub(16384);
                    }
                    _ => {}
                }
            }
        }
        Some(bounds)
    }
}
