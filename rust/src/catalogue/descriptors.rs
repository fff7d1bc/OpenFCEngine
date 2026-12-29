//! Mission registration order. A resource uses the same links in the
//! pending queue and in the catalog, and belongs to only one at a time.

use crate::records::Records;

pub(crate) const HEAD: u32 = 0x4a2c4c;
pub(crate) const TAIL: u32 = 0x4a2c48;
pub const RPNS_BASE: u32 = 0x511f74;
pub const NEXT: u32 = 12;
pub const PREVIOUS: u32 = 16;
pub const TAG: u32 = 24;
pub const ID: u32 = 28;

/// A stream item stores its data start separately from its byte count.
pub fn data(r: Records<'_>, entry: u32, minimum: u32) -> Option<(u32, u32)> {
    let base = r.u32(entry);
    let bytes = r.u32(entry + 32);
    (bytes >= minimum && r.readable(base, bytes as usize)).then_some((base, bytes))
}

/// Cnet and Cdcs keep the first owner, even if a duplicate is malformed.
/// Validate before publishing so rejection never leaves a dangling link.
pub fn unique(
    r: Records<'_>,
    entry: u32,
    release: impl FnOnce(u32),
    load: impl FnOnce(Records<'_>, u32) -> bool,
) -> bool {
    let duplicate = matching(r, entry) != 0;
    if !duplicate && load(r, entry) {
        return true;
    }
    release(entry);
    duplicate
}

pub fn publish(r: Records<'_>, entry: u32) {
    r.set_u32(entry + 8, 0);
    add(r, entry);
}

pub fn add(r: Records<'_>, entry: u32) {
    let tail = r.u32(TAIL);
    r.set_u32(entry + NEXT, 0);
    r.set_u32(entry + PREVIOUS, tail);
    if tail == 0 {
        r.set_u32(HEAD, entry);
    } else {
        r.set_u32(tail + NEXT, entry);
    }
    r.set_u32(TAIL, entry);
}

pub fn find(r: Records<'_>, tag: u32, id: u32) -> u32 {
    let mut entry = r.u32(HEAD);
    while entry != 0 {
        if r.u32(entry + TAG) == tag && r.u32(entry + ID) == id {
            break;
        }
        entry = r.u32(entry + NEXT);
    }
    entry
}

pub fn matching(r: Records<'_>, entry: u32) -> u32 {
    if r.u32(HEAD) == 0 {
        return 0;
    }
    find(r, r.u32(entry + TAG), r.u32(entry + ID))
}

fn unlink(r: Records<'_>, entry: u32) {
    let previous = r.u32(entry + PREVIOUS);
    let next = r.u32(entry + NEXT);
    r.set_u32(if previous == 0 { HEAD } else { previous + NEXT }, next);
    r.set_u32(if next == 0 { TAIL } else { next + PREVIOUS }, previous);
}

pub fn clear(r: Records<'_>, release: impl Fn(u32)) {
    while r.u32(HEAD) != 0 {
        let entry = r.u32(HEAD);
        unlink(r, entry);
        release(entry);
    }
    r.set_u32(TAIL, 0);
}

/// RPNS replaces the previous owner. Ordinary duplicates discard only
/// the incoming allocation. Later records resolve offsets at dequeue time.
pub fn register_rpns(r: Records<'_>, entry: u32, release: impl FnOnce(u32)) {
    let previous = matching(r, entry);
    if previous != 0 {
        unlink(r, previous);
        release(previous);
    }
    add(r, entry);
    r.set_u32(RPNS_BASE, r.u32(entry));
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn replacement_unlinks_the_old_middle_entry_before_releasing_it() {
        let [first, old, last, new] = [0x4a0000, 0x4a0040, 0x4a0080, 0x4a00c0];
        fixture(0x4a0000, 0x80000, |r| {
            for (key, id) in [(first, 1), (old, 2), (last, 3), (new, 2)] {
                r.set_u32(key + ID, id);
                r.set_u32(key, key + 48);
            }
            add(r, first);
            register_rpns(r, old, |_| unreachable!());
            add(r, last);
            register_rpns(r, new, |entry| {
                assert_eq!(entry, old);
                assert_eq!(r.u32(first + NEXT), last);
                assert_eq!(r.u32(last + PREVIOUS), first);
                assert_eq!(r.u32(RPNS_BASE), old + 48);
                assert_eq!(find(r, 0, 2), 0);
            });
            assert_eq!(find(r, 0, 2), new);
            assert_eq!(r.u32(RPNS_BASE), new + 48);
            clear(r, |entry| assert_ne!(r.u32(HEAD), entry));
            assert_eq!((r.u32(HEAD), r.u32(TAIL)), (0, 0));
        });
    }
}
