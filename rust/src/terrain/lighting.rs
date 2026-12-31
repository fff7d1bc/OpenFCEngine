//! Mission updates age one shared 16 × 16 grid. The tactical map and
//! both player views select brightness and scrolling without aging it.
use super::{
    level::LIGHT_COUNT,
    sections::{CAPACITY, LIGHT_GRIDS, LIGHT_SLOT},
};
use crate::{actors::CLOCK, geometry::sincos, random, records::Records};

const SIDE: u32 = 16;
const CELLS: u32 = SIDE * SIDE;
pub(super) const LIGHT_SAMPLES: u32 = 0x4a3b08;
const PEAKS: u32 = LIGHT_SAMPLES + CELLS;
const CARRY: u32 = PEAKS + CELLS;
pub(super) const DYNAMIC: u32 = CARRY + 1;

pub(crate) const CURRENT: u32 = LIGHT_COUNT + 1;
pub(crate) const BRIGHTNESS: u32 = 0x4a3078;
pub(crate) const SCROLL: u32 = 0x4a3ab8;
const SPEED_U: u32 = 968;
const SPEED_V: u32 = 969;

pub fn age(r: Records<'_>, elapsed: u32) {
    if r.u8(DYNAMIC) == 0 {
        return;
    }
    let time = elapsed.wrapping_add(u32::from(r.u8(CARRY))) as i32;
    let step = time / 4;
    // The *quotient* supplies the next carry. An exact zero stays dark
    // until the next decrement. Expired cells draw in ascending order.
    r.set_u8(CARRY, (step & 3) as u8);
    for i in 0..CELLS {
        let left = i32::from(r.u8(LIGHT_SAMPLES + i)) - step;
        let next = if left < 0 {
            let peak = 64 + (random::primary() & 63) as u8;
            r.set_u8(PEAKS + i, peak);
            2 * peak
        } else {
            left as u8
        };
        r.set_u8(LIGHT_SAMPLES + i, next);
    }
}

/// Read the installed effect, independent of the current animation phase.
/// A section with no light grid can inherit brightness from its neighbour.
pub(crate) fn scrolling_grid(r: Records<'_>, section: u32) -> bool {
    if r.u8(section + SPEED_U) == 0 && r.u8(section + SPEED_V) == 0 {
        return false;
    }
    let slot = r.u8(section + LIGHT_SLOT);
    usize::from(slot) < CAPACITY
        && slot < r.u8(LIGHT_COUNT)
        && r.u32(LIGHT_GRIDS + 4 * u32::from(slot)) >> 28 == 1
}

pub fn select(r: Records<'_>, section: u32) {
    let slot = r.u8(section + LIGHT_SLOT);
    // No grid (0xff) preserves the previous selection. Adjacent sections
    // using the same grid may still scroll at different rates.
    if usize::from(slot) < CAPACITY && slot != r.u8(CURRENT) {
        r.set_u8(CURRENT, slot);
        let descriptor = r.u32(LIGHT_GRIDS + 4 * u32::from(slot));
        match descriptor >> 28 {
            0 => pulse(r, descriptor),
            1 => countdown(r, descriptor),
            _ => {}
        }
    }
    let clock = r.u32(CLOCK);
    let u = scroll(r.u8(section + SPEED_U) as i8, clock);
    let v = scroll(r.u8(section + SPEED_V) as i8, clock);
    r.set_u16(SCROLL, (u | (v << 8)) as u16);
}

fn countdown(r: Records<'_>, descriptor: u32) {
    let shift = descriptor & 31;
    let base = ((descriptor >> 8) & 255) << shift;
    for i in 0..CELLS {
        let left = i32::from(r.u8(LIGHT_SAMPLES + i));
        let peak = i32::from(r.u8(PEAKS + i));
        let folded = peak - (left - peak).abs();
        // This path wraps before the signed shift, with no saturation.
        let level = (base as i32).wrapping_add(folded) >> shift;
        r.set_u8(BRIGHTNESS + i, level as u8);
    }
}

fn pulse(r: Records<'_>, descriptor: u32) {
    let base = ((descriptor >> 8) & 255) as i32;
    let step = 256 << ((descriptor >> 16) & 15);
    let shift = 8 + ((descriptor >> 20) & 15);
    let clock = (descriptor & 255).wrapping_mul(r.u32(CLOCK));
    let row_step = if descriptor & 0x0f00_0000 != 0 {
        step
    } else {
        0
    };
    let mask = SIDE * step - 1;
    for row in 0..SIDE {
        let phase = clock.wrapping_add((SIDE - 1 - row) * row_step);
        for col in 0..SIDE {
            let angle = phase.wrapping_add((SIDE - 1 - col) * step) & mask;
            // A long pulse leaves a flat interval after one full turn.
            let delta = if angle < 4096 {
                sincos(r, angle as u16).0 >> shift
            } else {
                0
            };
            let level = (base + delta).clamp(0, 255);
            r.set_u8(BRIGHTNESS + SIDE * row + col, level as u8);
        }
    }
}

fn scroll(speed: i8, clock: u32) -> u32 {
    if speed > 32 {
        // Fast positive rates switch between the two 28-pixel banks.
        return if (speed as u32 - 32).wrapping_mul(clock) & 1024 != 0 {
            28
        } else {
            0
        };
    }
    let phase = u32::from(speed.unsigned_abs()).wrapping_mul(clock);
    let offset = ((phase as i32) >> 6) % 28;
    if speed < 0 {
        (27 - offset) as u32
    } else {
        offset as u32
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn only_a_live_scrolling_grid_qualifies_for_a_surface_shadow() {
        fixture(0x480000, 0xa0000, |r| {
            let section = 0x4a9001;
            r.set_u8(section + LIGHT_SLOT, 0);
            r.set_u8(section + SPEED_U, 2);
            r.set_u32(LIGHT_GRIDS, 0x10009102);
            assert!(!scrolling_grid(r, section));
            r.set_u8(LIGHT_COUNT, 1);
            assert!(scrolling_grid(r, section));
            r.set_u8(section + SPEED_U, 0);
            assert!(!scrolling_grid(r, section));
            r.set_u8(section + SPEED_V, 255);
            assert!(scrolling_grid(r, section));
            r.set_u8(section + LIGHT_SLOT, u8::MAX);
            assert!(!scrolling_grid(r, section));
            r.set_u8(section + LIGHT_SLOT, 0);
            r.set_u32(LIGHT_GRIDS, 0x01416408);
            assert!(!scrolling_grid(r, section));
        });
    }

    #[test]
    fn reusing_a_grid_preserves_brightness_but_recomputes_scroll() {
        fixture(0x480000, 0xa0000, |r| {
            let section = 0x4a9001;
            r.set_u8(CURRENT, u8::MAX);
            r.set_u32(LIGHT_GRIDS, 0x1000ff01);
            r.set_u8(LIGHT_SAMPLES, 6);
            r.set_u8(PEAKS, 4);
            select(r, section);
            assert_eq!(r.u8(BRIGHTNESS), 0);
            r.set_u8(LIGHT_SAMPLES, 0);
            r.set_u8(section + SPEED_U, 33);
            r.set_u8(section + SPEED_V, 255);
            r.set_u32(CLOCK, 1024);
            select(r, section);
            assert_eq!(r.u8(BRIGHTNESS), 0);
            assert_eq!(r.u16(SCROLL), 28 | (11 << 8));
            r.set_u8(section + LIGHT_SLOT, u8::MAX);
            select(r, section);
            assert_eq!(r.u8(CURRENT), 0);
        });
    }

    #[test]
    fn negative_rates_and_wrapping_clocks_keep_signed_remainders() {
        assert_eq!(scroll(-128, 1), 25);
        assert_eq!(scroll(32, u32::MAX), u32::MAX);
        assert_eq!(scroll(-32, u32::MAX), 28);
        assert_eq!(scroll(33, 1023), 0);
        assert_eq!(scroll(33, 1024), 28);
        assert_eq!(scroll(33, 2048), 0);
    }
}
