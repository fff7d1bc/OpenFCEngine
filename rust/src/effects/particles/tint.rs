//! Short periods disable the ramp. Narrow each signed slope before
//! deciding whether to exchange the two authored color bounds.
use super::{Records, half};

pub(super) fn set_rate(r: Records<'_>, low: u32, field: u32, difference: i32, period: u16) {
    let rate = if (16..=32767).contains(&period) {
        (difference * 4096 / i32::from(period)) as i16
    } else {
        0
    };
    r.set_u16(field, rate as u16);
    if rate < 0 {
        let start = r.u8(low);
        r.set_u8(low, r.u8(low + 3));
        r.set_u8(low + 3, start);
    }
}

pub(super) fn delta(rate: i16, ticks: u32) -> i32 {
    i32::from(rate).wrapping_mul(ticks as i32) / 300
}

pub(super) fn advance(r: Records<'_>, low: u32, field: u32, delta: i32) -> bool {
    if delta == 0 {
        return false;
    }
    let sum = i32::from(r.u8(field)) + delta;
    let limit = i32::from(r.u8(low + if delta < 0 { 0 } else { 3 }));
    // Equality counts as reaching a bound. Discard any overshoot.
    let reached = if delta < 0 {
        sum <= limit
    } else {
        sum >= limit
    };
    r.set_u8(field, if reached { limit as u8 } else { sum as u8 });
    reached
}

const MODE: u32 = 140;
const LOW: u32 = 143;
const RATE: u32 = 150;
const PERIOD: u32 = 166;
const MASK: u32 = 20;
pub(crate) const RED: u32 = 21;

pub(super) fn begin(r: Records<'_>, owner: u32) {
    let first = owner + LOW;
    let serial = r.u8(owner + MODE) & 1 != 0;
    let sum: i32 = (0..3).map(|i| i32::from(r.u8(first + i))).sum();
    let period = r.u16(owner + PERIOD);
    for i in 0..3 {
        let difference = if serial {
            sum
        } else {
            i32::from(r.u8(first + 3 + i)) - i32::from(r.u8(first + i))
        };
        set_rate(r, first + i, owner + RATE + 2 * i, difference, period);
    }
}

pub(super) fn start(r: Records<'_>, owner: u32, cell: u32) {
    for i in 0..3 {
        let negative = half(r, owner + RATE + 2 * i) < 0;
        r.set_u8(
            cell + RED + i,
            r.u8(owner + LOW + i + if negative { 3 } else { 0 }),
        );
    }
}

pub(super) fn steps(r: Records<'_>, owner: u32, ticks: u32) -> [i32; 3] {
    core::array::from_fn(|i| {
        delta(
            r.u16(owner + RATE + 2 * i as u32) as i16,
            ticks.wrapping_mul(4),
        )
    })
}

fn fade(r: Records<'_>, cell: u32, mut budget: i32) {
    // Red gates the entire BGR pass. A negative budget brightens the
    // first nonzero lane and ends the pass immediately.
    if r.u8(cell + RED) == 0 {
        return;
    }
    for i in (0..3).rev() {
        let field = cell + RED + i;
        let level = i32::from(r.u8(field));
        if level == 0 {
            continue;
        }
        if budget <= level {
            r.set_u8(field, (level - budget) as u8);
            return;
        }
        r.set_u8(field, 0);
        budget -= level;
    }
}

fn direction(mode: u8, mask: u8, i: u32) -> i32 {
    if mode & 1 != 0 {
        return i32::from(i == 0 && mask & 1 == 0);
    }
    if mode & 2 != 0 {
        if mask & (8 << i) != 0 { -1 } else { 1 }
    } else {
        i32::from(mask & (1 << i) == 0)
    }
}

pub(super) fn apply(r: Records<'_>, owner: u32, cell: u32, offsets: [i32; 3]) {
    let mode = r.u8(owner + MODE);
    let mask = r.u8(cell + MASK);
    if mode & 1 != 0 {
        fade(r, cell, offsets[0] * direction(mode, mask, 0));
        return;
    }
    for (i, step) in offsets.into_iter().enumerate() {
        let i = i as u32;
        let amount = step * direction(mode, mask, i);
        if advance(r, owner + LOW + i, cell + RED + i, amount) {
            let state = r.u8(cell + MASK);
            r.set_u8(
                cell + MASK,
                if mode & 2 != 0 {
                    state ^ (8 << i)
                } else {
                    state | (1 << i)
                },
            );
        }
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn red_gates_the_shared_budget_but_blue_spends_it_first() {
        crate::records::fixture(0x490000, 0x10000, |r| {
            let cell = 0x490400;
            for (red, budget, expected) in [
                (0, 12, [0, 9, 7]),
                (11, 7, [11, 9, 0]),
                (11, 12, [11, 4, 0]),
                (11, 21, [6, 0, 0]),
                (11, 33, [0, 0, 0]),
                (11, -3, [11, 9, 10]),
            ] {
                r.set_u8(cell + RED, red);
                r.set_u8(cell + RED + 1, 9);
                r.set_u8(cell + RED + 2, 7);
                fade(r, cell, budget);
                let actual = core::array::from_fn(|i| r.u8(cell + RED + i as u32));
                assert_eq!(actual, expected);
            }
        });
    }
    use super::*;
    #[test]
    fn direction_masks_keep_the_serial_budget_on_red() {
        for mode in 0..=u8::MAX {
            for mask in 0..=u8::MAX {
                for lane in 0..3 {
                    let bit = 1 << lane;
                    let expected = match mode % 4 {
                        1 | 3 => i32::from(lane == 0 && mask & 1 == 0),
                        2 => {
                            if mask & (bit << 3) == 0 {
                                1
                            } else {
                                -1
                            }
                        }
                        _ => i32::from(mask & bit == 0),
                    };
                    assert_eq!(direction(mode, mask, lane), expected);
                }
            }
        }
    }
    #[test]
    fn four_frame_product_wraps_before_signed_division() {
        for rate in i16::MIN..=i16::MAX {
            for ticks in [
                0u32,
                1,
                8,
                74,
                75,
                76,
                300,
                16384,
                16385,
                65535,
                0x40000001,
                u32::MAX,
            ] {
                let product = (i64::from(rate) * i64::from(ticks) * 4) as i32;
                assert_eq!(delta(rate, ticks.wrapping_mul(4)), product / 300);
            }
        }
    }
}
