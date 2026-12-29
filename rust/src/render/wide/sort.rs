//! The original depth range decides which surfaces tie. Align extensions
//! to whole buckets. A new extremum must never separate an existing pair
//! of equal-rank surfaces, even when the new minimum is negative.
use super::MAX_PACKETS;
use crate::{records::Records, render::packet::BYTES};
use core::ops::Range;

const BITS: u32 = 11;
const BINS: usize = 1 << BITS;
#[derive(Clone, Copy)]
struct Entry {
    address: u32,
    rank: u32,
}
pub(super) struct Buckets {
    entries: [Entry; MAX_PACKETS as usize],
    scratch: [Entry; MAX_PACKETS as usize],
}

fn depths(r: Records<'_>, keys: Range<u32>) -> Option<(i32, i32)> {
    let mut low = i32::MAX;
    let mut high = i32::MIN;
    for key in keys.step_by(BYTES as usize) {
        let depth = r.u32(key) as i32;
        if depth == 0 {
            continue;
        }
        if depth.unsigned_abs() >= 1 << 30 {
            return None;
        }
        low = low.min(depth);
        high = high.max(depth);
    }
    Some((low, high))
}

impl Buckets {
    pub const EMPTY: Self = Self {
        entries: [Entry {
            address: 0,
            rank: 0,
        }; MAX_PACKETS as usize],
        scratch: [Entry {
            address: 0,
            rank: 0,
        }; MAX_PACKETS as usize],
    };

    /// Stable, far to near. Zero denotes a late overlay. The final pass
    /// replaces every key with the link to the next packet.
    pub fn link(
        &mut self,
        r: Records<'_>,
        original: Range<u32>,
        merged: Range<u32>,
    ) -> Option<u32> {
        let (mut low, mut high) = depths(r, original)?;
        let (first, last) = depths(r, merged.clone())?;
        if high < low {
            (low, high) = (first, last);
        }
        let span = high.saturating_sub(low).max(0);
        let shift = (span.checked_add(1023)? as u32 / 1024).max(1).ilog2() + 1;
        let mask = (1 << shift) - 1;
        let origin = (first as u32).wrapping_sub((first as u32).wrapping_sub(low as u32) & mask);
        let rank = |key: u32| (key.wrapping_sub(origin) >> shift) + 1;
        let mut top = if last < first { 0 } else { rank(last as u32) };
        let count = ((merged.end - merged.start) / BYTES) as usize;
        let mut source = &mut self.entries[..count];
        let mut output = &mut self.scratch[..count];
        for (entry, address) in source.iter_mut().zip(merged.step_by(BYTES as usize)) {
            let key = r.u32(address);
            *entry = Entry {
                address,
                rank: if key == 0 { 0 } else { rank(key) },
            };
        }
        // A sparse range can exceed 1024 buckets. Most frames need
        // just one radix pass. Storage is bounded by the packet limit.
        while top != 0 {
            let mut offsets = [0u32; BINS];
            for entry in source.iter() {
                offsets[entry.rank as usize & (BINS - 1)] += 1;
            }
            let mut next = 0;
            for index in offsets.iter_mut().rev() {
                let size = *index;
                *index = next;
                next += size;
            }
            for &Entry { address, rank } in source.iter() {
                let index = &mut offsets[rank as usize & (BINS - 1)];
                output[*index as usize] = Entry {
                    address,
                    rank: rank >> BITS,
                };
                *index += 1;
            }
            core::mem::swap(&mut source, &mut output);
            top >>= BITS;
        }
        let mut head = 0;
        for entry in source.iter().rev() {
            r.set_u32(entry.address, head);
            head = entry.address;
        }
        Some(head)
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    const STOCK: u32 = 0x500000;
    const DISPLAY: u32 = STOCK + 8 * BYTES;
    fn order(input: &[i32], wanted: &[u32]) {
        fixture(STOCK, 0x10000, |r| {
            // Span 1099 selects four-unit buckets anchored at 1.
            for (i, key) in [1, 1100].into_iter().enumerate() {
                r.set_u32(STOCK + i as u32 * BYTES, key);
            }
            for (i, key) in input.iter().enumerate() {
                r.set_u32(DISPLAY + i as u32 * BYTES, *key as u32);
            }
            let mut buckets = Buckets::EMPTY;
            let mut head = buckets
                .link(
                    r,
                    STOCK..STOCK + 2 * BYTES,
                    DISPLAY..DISPLAY + input.len() as u32 * BYTES,
                )
                .unwrap();
            for index in wanted {
                assert_eq!(head, DISPLAY + index * BYTES);
                head = r.u32(head);
            }
            assert_eq!(head, 0);
            assert_eq!(r.u32(STOCK), 1);
            assert_eq!(r.u32(STOCK + BYTES), 1100);
        });
    }
    #[test]
    fn sparse_margin_keeps_original_ties_and_zero_last() {
        order(
            &[0, 1, -200000000, 4, 8, -2, 7, 0, 500000000],
            &[8, 4, 6, 1, 3, 5, 2, 0, 7],
        );
        order(&[0, 0, 0], &[0, 1, 2]);
    }
    #[test]
    fn invalid_key_keeps_every_depth_intact() {
        fixture(STOCK, 0x10000, |r| {
            let mut buckets = Buckets::EMPTY;
            for key in [i32::MIN, -0x40000000, 0x40000000, i32::MAX] {
                r.set_u32(DISPLAY, 12);
                r.set_u32(DISPLAY + BYTES, key as u32);
                assert!(
                    buckets
                        .link(r, STOCK..STOCK, DISPLAY..DISPLAY + 2 * BYTES)
                        .is_none()
                );
                assert_eq!(r.u32(DISPLAY), 12);
                assert_eq!(r.u32(DISPLAY + BYTES), key as u32);
            }
        });
    }
}
