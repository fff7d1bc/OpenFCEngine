//! Relocate a Cfun resource in place. The table is visible before a row
//! draws its first countdown, including to a mission replay observer.
use super::{ACTION, CONDITION, COUNT, COUNTDOWN, PERIOD, ROW_BYTES, TABLE};
use crate::{
    catalogue::{chunks, descriptors},
    records::Records,
};

const RULES: u32 = u32::from_be_bytes(*b"tFUN");
const TEXT: u32 = u32::from_be_bytes(*b"tEXT");

pub fn load(r: Records<'_>, item: u32, mut draw: impl FnMut() -> u32) {
    descriptors::add(r, item);
    let base = r.u32(item);
    let bytes = r.u32(item + 32);
    let id = r.u32(item + descriptors::ID);
    let header = chunks::header(r, base, bytes, RULES, id);
    let programs = chunks::body(r, base, bytes, TEXT, id);
    if header == 0 || (id != 0 && programs == 0) {
        r.set_u32(COUNT, 0);
        r.set_u32(TABLE, 0);
        return;
    }
    let count = (r.u32(header + 4) - chunks::HEADER) / ROW_BYTES;
    let table = header + chunks::HEADER;
    r.set_u32(COUNT, count);
    r.set_u32(TABLE, table);
    for index in 0..count {
        let row = table + index * ROW_BYTES;
        start(r, row, &mut draw);
        for bank in [CONDITION, ACTION] {
            r.set_u32(row + bank, r.u32(row + bank).wrapping_add(programs));
        }
    }
}

// Authored periods use 60 Hz units. The live clock has 300 units per second.
pub(super) const PERIOD_UNIT: u32 = 5;

fn start(r: Records<'_>, row: u32, draw: &mut impl FnMut() -> u32) {
    // Scale before testing the sign. Negative periods wait the entire
    // interval. Every nonnegative value, including zero, takes a draw.
    let scaled = r.u32(row + PERIOD).wrapping_mul(PERIOD_UNIT) as i32;
    let period = scaled.unsigned_abs();
    r.set_u32(row + PERIOD, period);
    let delay = if scaled < 0 {
        period
    } else {
        let sample = draw();
        sample.checked_rem(r.u32(row + PERIOD)).unwrap_or_default()
    };
    r.set_u32(row + COUNTDOWN, delay);
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn only_the_scaled_sign_suppresses_the_first_draw() {
        fixture(0x10000, 0x10000, |r| {
            let row = 0x10000;
            for (units, period, draws, delay) in [
                (u32::MAX, 5, 0, 5),
                (0, 0, 1, 0),
                (1, 5, 1, 3),
                (0x20000000, 0x60000000, 0, 0x60000000),
                (0x80000000, 0x80000000, 0, 0x80000000),
                (0xa0000000, 0x20000000, 1, 8),
            ] {
                r.set_u32(row + PERIOD, units);
                let mut count = 0;
                start(r, row, &mut || {
                    count += 1;
                    8
                });
                assert_eq!(r.u32(row + PERIOD), period);
                assert_eq!(r.u32(row + COUNTDOWN), delay);
                assert_eq!(count, draws);
            }
        })
    }

    #[test]
    fn a_zero_id_uses_unrelocated_programs_and_rereads_the_period_after_drawing() {
        let base = 0x4a5000;
        let item = base + 128;
        let row = base + chunks::HEADER;
        fixture(0x4a0000, 0x10000, |r| {
            r.set_u32(item, base);
            r.set_u32(item + 32, chunks::HEADER + ROW_BYTES);
            r.set_u32(base, RULES);
            r.set_u32(base + 4, chunks::HEADER + ROW_BYTES);
            r.set_u32(row + PERIOD, 1);
            r.set_u32(row + CONDITION, 42);
            r.set_u32(row + ACTION, u32::MAX);
            load(r, item, || {
                assert_eq!((r.u32(TABLE), r.u32(COUNT)), (row, 1));
                assert_eq!(r.u32(row + PERIOD), 5);
                r.set_u32(row + PERIOD, 3);
                8
            });
            assert_eq!(r.u32(row + COUNTDOWN), 2);
            assert_eq!(r.u32(row + CONDITION), 42);
            assert_eq!(r.u32(row + ACTION), u32::MAX);
        })
    }
}
