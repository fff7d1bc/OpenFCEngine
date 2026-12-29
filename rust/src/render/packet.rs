//! A packet can reuse bytes from an earlier draw. Allocating a slot
//! advances the cursor immediately. Each producer writes only its fields.
use crate::records::Records;

pub(crate) const RECORDS: u32 = 0x499b0c;
pub(crate) const CAPACITY: u32 = 5024;
pub(crate) const VIEW_INDEX: u32 = 0x499b24;
pub const CURSOR: u32 = 0x511dc0;
pub const BYTES: u32 = 56;
pub const COMMAND: u32 = 4;
pub const FORMAT: u32 = 5;
pub const BLEND: u32 = 6;
pub const SLOT: u32 = 7;
pub const UV: u32 = 8;
pub const PALETTE: u32 = 16;
pub const PIXELS: u32 = 20;
pub const COLOUR: u32 = 24;
pub const XY: u32 = 40;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Packet(pub u32);

impl Packet {
    pub fn allocate(r: Records<'_>) -> Self {
        let start = r.u32(CURSOR);
        r.set_u32(CURSOR, start + BYTES);
        Self(start)
    }

    pub fn xy(self, i: u32) -> u32 {
        self.0 + XY + 4 * i
    }
    pub fn uv(self, i: u32) -> u32 {
        self.0 + UV + 2 * i
    }
    pub fn colour(self, i: u32) -> u32 {
        self.0 + COLOUR + 4 * i
    }

    /// Ribbons and sprites refer to the sheet slot directly. Their
    /// neutral palette starts halfway through the brightness variants.
    pub fn sheet(self, r: Records<'_>, id: u32) {
        let sheet = r.u32(crate::terrain::level::SHEETS.wrapping_add(id << 2));
        r.set_u32(
            self.0 + PALETTE,
            r.u32(sheet + 48).wrapping_add(super::material::RGB_PALETTE),
        );
        r.set_u8(self.0 + FORMAT, (r.u32(sheet + 36) >> 16) as u8 & 15);
        r.set_u32(self.0 + PIXELS, r.u32(sheet + 40));
    }

    /// The right and bottom endpoints are inclusive, even for an
    /// extent of zero, which wraps to the preceding byte.
    pub fn crop(self, r: Records<'_>, [u, v]: [u8; 2], [width, height]: [u8; 2]) {
        let right = u.wrapping_add(width).wrapping_sub(1);
        let bottom = v.wrapping_add(height).wrapping_sub(1);
        for i in 0..4 {
            r.set_u8(self.uv(i), if i == 0 || i == 3 { u } else { right });
            r.set_u8(self.uv(i) + 1, if i < 2 { v } else { bottom });
        }
    }

    pub fn set_xy(self, r: Records<'_>, i: u32, [x, y]: [i32; 2]) {
        r.set_u16(self.xy(i), x as u16);
        r.set_u16(self.xy(i) + 2, y as u16);
    }
}

/// The two ends of a strip project independently at their own depth.
pub fn radius(size: u32, depth: i16) -> i32 {
    let numerator = (size << 12) as i32;
    if depth == 0 {
        numerator
    } else {
        numerator.wrapping_div(i32::from(depth))
    }
}

pub fn strip_offsets([x, y]: [i32; 2], [u, v]: [i32; 2], radii: [i32; 2]) -> [[i32; 2]; 2] {
    let normal = [v - y, x - u];
    let length = crate::geometry::distance2(normal[0], normal[1]);
    // Quantize each end before multiplying. A collapsed strip still
    // receives its original material with both offsets zero.
    radii.map(|radius| {
        let scale = (radius << 10).checked_div(length).unwrap_or(0);
        normal.map(|axis| axis.wrapping_mul(scale) >> 10)
    })
}

/// A triangle gives its first vertex one extra share. The coordinates
/// here are signed halfwords, so the weighted total always fits in i32.
pub fn polygon_depth(corners: u32, [a, b, c, d]: [i32; 4]) -> i32 {
    if corners == 3 {
        (6 * a + 5 * (b + c)) >> 4
    } else {
        (a + b + c + d) >> 2
    }
}

/// Screen winding uses the sign bit of a wrapping 32-bit determinant.
pub fn backface(a: u32, b: u32, c: u32) -> bool {
    let point = |xy: u32| [i32::from(xy as i16), i32::from((xy >> 16) as i16)];
    let [x, y] = point(a);
    let [bx, by] = point(b);
    let [cx, cy] = point(c);
    (bx - x)
        .wrapping_mul(cy - y)
        .wrapping_sub((cx - x).wrapping_mul(by - y))
        < 0
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn screen_winding_uses_the_low_word_even_when_the_true_area_is_larger() {
        let point = |xy: u32| [i64::from(xy as i16), i64::from((xy >> 16) as i16)];
        for a in [0x8000_8000, 0x7fff_7fff, 0x8000_7fff, 0xffff_0001, 0] {
            for b in [0x0000_0000, 0x8000_7fff, 0x8000_8000, 0x7fff_8000] {
                for c in [0x7fff_7fff, 0x7fff_8000, 0x0001_ffff, 0] {
                    let [x, y] = point(a);
                    let [u, v] = point(b);
                    let [s, t] = point(c);
                    let area = (u - x) * (t - y) - (s - x) * (v - y);
                    assert_eq!(backface(a, b, c), (area as i32) < 0);
                }
            }
        }
    }
    #[test]
    fn depth_keeps_the_first_corner_weight_and_floors_negative_values() {
        for a in -16..=16 {
            for b in -16..=16 {
                for c in -16..=16 {
                    let d = -b * 3;
                    assert_eq!(
                        polygon_depth(3, [a, b, c, d]),
                        (5 * (a + b + c) + a).div_euclid(16)
                    );
                    assert_eq!(
                        polygon_depth(4, [a, b, c, d]),
                        (a + b + c + d).div_euclid(4)
                    );
                }
            }
        }
    }
}
