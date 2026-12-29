//! A channel selects a frame of texture coordinates and writes it into
//! live terrain or model data. Both source and destination start relative
//! to their own table, even when the descriptor is unaligned.

use super::chunks::{HEADER, Span};
use crate::records::Records;
use core::ops::Range;

pub const TERRAIN: u32 = 0x50dc50;
pub const MODEL_PALETTES: u32 = 0x4a057c;
pub const MODEL_SURFACES: u32 = 0x4a0580;
pub const BYTES: u32 = 16;

pub fn width(flags: u8) -> u32 {
    if flags & 1 != 0 { 8 } else { 6 }
}

fn period(count: u8, ticks: i16) -> u16 {
    // Periodic channels replace the signed duration with its reciprocal.
    // Zero retains the low halfword of a full cycle, also zero.
    let divisor = i32::from(count) * i32::from(ticks);
    131072i32.checked_div(divisor).unwrap_or(0) as u16
}

/// Relocate a list in the unpublished descriptor. A failed list may be
/// discarded with its owner but must never become the live list head.
pub fn bind(r: Records<'_>, chunk: &Span, target: Range<u32>) -> Option<()> {
    let payload = chunk.span.checked_sub(HEADER)?;
    let count = r.u32(chunk.key + 8);
    if count > payload / BYTES {
        return None;
    }
    let frames = chunk.key + HEADER + count * BYTES;
    let available = payload - count * BYTES;
    for i in 0..count {
        let key = chunk.key + HEADER + i * BYTES;
        let size = width(r.u8(key + 3));
        let n = r.u8(key);
        let mode = r.u8(key + 2);
        // A ping-pong channel reverses to the second frame at the start.
        if n == 0 || r.u8(key + 1) >= n || (mode == 2 && n < 2) {
            return None;
        }
        let source = r.u32(key + 8);
        let dest = r.u32(key + 12);
        if source.checked_add(size * u32::from(n))? > available
            || dest.checked_add(size)? > target.end - target.start
        {
            return None;
        }
        r.set_u32(key + 8, frames + source);
        r.set_u32(key + 12, target.start + dest);
        if mode >= 16 {
            r.set_u16(key + 4, period(n, r.u16(key + 4) as i16));
        }
    }
    Some(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn signed_period_divides_before_truncation() {
        for ticks in i16::MIN..=i16::MAX {
            for frames in [0, 1, 2, 3, 127, 255] {
                let divisor = i64::from(ticks) * i64::from(frames);
                let expected = if divisor == 0 { 0 } else { 131072 / divisor };
                assert_eq!(period(frames, ticks), expected as u16);
            }
        }
    }

    #[test]
    fn both_frame_and_destination_must_fit_their_own_table() {
        let key = 0x1_fffd;
        let chunk = Span {
            key,
            span: 40,
            tag: 0,
        };
        fixture(0x10000, 0x10100, |r| {
            let channel = key + HEADER;
            let target = key + 64;
            r.set_u32(key + 8, 1);
            for (count, index, mode, flags, src, dest, valid) in [
                (2, 1, 2, 0, 0, 2, true),
                (1, 0, 0, 1, 4, 0, true),
                (1, 0, 2, 0, 0, 0, false),
                (2, 2, 0, 0, 0, 0, false),
                (0, 0, 0, 0, 0, 0, false),
                (2, 0, 0, 1, 0, 0, false),
                (1, 0, 0, 1, 5, 0, false),
                (1, 0, 0, 1, 4, 1, false),
                (1, 0, 0, 0, u32::MAX, 0, false),
                (1, 0, 0, 0, 0, u32::MAX, false),
            ] {
                r.set_u8(channel, count);
                r.set_u8(channel + 1, index);
                r.set_u8(channel + 2, mode);
                r.set_u8(channel + 3, flags);
                r.set_u32(channel + 8, src);
                r.set_u32(channel + 12, dest);
                assert_eq!(bind(r, &chunk, target..target + 8).is_some(), valid);
                if valid {
                    assert_eq!(r.u32(channel + 8), channel + BYTES + src);
                    assert_eq!(r.u32(channel + 12), target + dest);
                }
            }
        });
    }
}
