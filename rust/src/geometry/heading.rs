//! Signed heading in a 24-bit turn. Pitch and yaw callers still need the
//! low twelve bits when negating or subtracting another angle.
use super::product;
use crate::records::Records;

const KNOTS: u32 = 0x48c110;
const QUARTER: i32 = 1 << 22;

/// Round the major axis down before taking its reciprocal. The magnitudes
/// stay signed for the octant comparison, including the minimum integer.
pub fn heading(r: Records<'_>, x: i32, y: i32) -> i32 {
    if x == 0 && y == 0 {
        return 0;
    }
    let (a, b) = (x.wrapping_abs(), y.wrapping_abs());
    let (minor, major) = (a.min(b), a.max(b));
    let half = (major >> 1) as u32;
    let scale = 0x8000_0000u32.checked_div(half).unwrap_or(0) as i32;
    let mut ratio = product(minor, scale);
    if (minor <= 0) != (major <= 0) {
        ratio = ratio.wrapping_neg();
    }

    // Interpolate in the measured knot table. Its slope is rounded before
    // multiplication and the final eight fractional bits are discarded.
    let key = KNOTS.wrapping_add_signed(4 * (ratio >> 12));
    let first = r.u32(key) as i32;
    let next = r.u32(key + 4) as i32;
    let slope = next.wrapping_sub(first).wrapping_mul(16).wrapping_add(8);
    let offset = first.wrapping_add(product(slope, ratio & 4095)) >> 8;
    let angle = if a < b { QUARTER - offset } else { offset };
    let angle = if x < 0 { 2 * QUARTER - angle } else { angle };
    if y < 0 { -angle } else { angle }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn diagonals_keep_their_sign_and_fraction() {
        crate::records::fixture(0x480000, 65536, |r| {
            assert_eq!(heading(r, 0, 0), 0);
            for i in 0..=17 {
                r.set_u32(KNOTS + 4 * i, i * (1 << 25) + 0x307);
            }
            for (x, y, expected) in [
                (65536, 0, 3),
                (0, 65536, QUARTER - 3),
                (-65536, 0, 2 * QUARTER - 3),
                (0, -65536, 3 - QUARTER),
                (65536, 65536, QUARTER / 2 + 3),
                (-65536, -65536, QUARTER / 2 + 3 - 2 * QUARTER),
                (65536, 31744, 1015811),
            ] {
                assert_eq!(heading(r, x, y), expected);
            }
        });
    }
}
