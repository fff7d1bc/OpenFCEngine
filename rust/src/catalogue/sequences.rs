//! A Cdcs descriptor owns the sprite sequence table. The bitmap key
//! points to its count, followed by the rows themselves.

use super::descriptors;
use crate::records::Records;

pub(crate) const TYPE_COUNT: u32 = 0x4a28ec;
pub(crate) const BITMAPS: u32 = 0x4a28f0;

pub fn load(r: Records<'_>, entry: u32) -> bool {
    let Some((base, bytes)) = descriptors::data(r, entry, 12) else {
        return false;
    };
    let bitmaps = base + 8;
    let count = r.u32(bitmaps);
    if count > (bytes - 12) / 8 {
        return false;
    }
    descriptors::publish(r, entry);
    r.set_u32(TYPE_COUNT, count);
    r.set_u32(BITMAPS, bitmaps);
    true
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn duplicate_leaves_the_first_sequence_live() {
        fixture(0x4a0000, 0x10000, |r| {
            let entry = 0x4a0000;
            let newer = entry + 96;
            r.set_u32(entry, entry + 48);
            r.set_u32(entry + 32, 12);
            r.set_u32(entry + 56, 1);
            assert!(!load(r, entry));
            assert_eq!(r.u32(BITMAPS), 0);
            r.set_u32(entry + 32, 20);
            let install = |key| descriptors::unique(r, key, |item| assert_eq!(item, newer), load);
            assert!(install(entry));
            assert!(install(newer));
            assert_eq!(r.u32(BITMAPS), entry + 56);
            assert_eq!(r.u32(TYPE_COUNT), 1);
        });
    }
}
