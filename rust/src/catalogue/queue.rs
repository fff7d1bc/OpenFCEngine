//! A control record can enter play before the next record is consumed.
//! The paused tail still belongs to the queue and keeps its file offsets.

use super::descriptors::{NEXT, PREVIOUS, RPNS_BASE};
use crate::records::Records;

#[cfg(test)]
use crate::mission::phase::LEAVE;
use crate::mission::phase::{PHASE, PLAY};
const OFFSETS: [u32; 3] = [36, 40, 44];

pub struct Queue {
    first: u32,
    last: u32,
}

impl Queue {
    pub const fn empty() -> Self {
        Self { first: 0, last: 0 }
    }

    pub fn append(&mut self, r: Records<'_>, item: u32) {
        r.set_u32(item + NEXT, 0);
        r.set_u32(item + PREVIOUS, self.last);
        if self.last == 0 {
            self.first = item;
        } else {
            r.set_u32(self.last + NEXT, item);
        }
        self.last = item;
    }

    pub fn pop(&mut self, r: Records<'_>) -> Option<u32> {
        let item = self.first;
        if item == 0 {
            return None;
        }
        self.first = r.u32(item + NEXT);
        if self.first == 0 {
            self.last = 0;
        } else {
            r.set_u32(self.first + PREVIOUS, 0);
        }
        Some(item)
    }

    pub fn take(&mut self, r: Records<'_>) -> Option<u32> {
        if self.first == 0 || r.u32(PHASE) == PLAY {
            return None;
        }
        let item = self.pop(r)?;
        for offset in OFFSETS {
            let field = item + offset;
            r.set_u32(field, r.u32(field).wrapping_add(r.u32(RPNS_BASE)));
        }
        Some(item)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn paused_offsets_use_the_new_base_and_rejection_does_not_relocate() {
        fixture(0x510000, 0x10000, |r| {
            let mut queue = Queue::empty();
            let [a, b] = [0x510000, 0x510040];
            r.set_u32(a + 36, u32::MAX);
            r.set_u32(PHASE, PLAY);
            r.set_u32(RPNS_BASE, 17);
            queue.append(r, a);
            assert_eq!(queue.take(r), None);
            queue.append(r, b);
            r.set_u32(PHASE, LEAVE);
            r.set_u32(RPNS_BASE, 22);
            assert_eq!(queue.take(r), Some(a));
            assert_eq!(OFFSETS.map(|key| r.u32(a + key)), [21, 22, 22]);
            assert_eq!(r.u32(b + PREVIOUS), 0);
            assert_eq!(queue.pop(r), Some(b));
            assert_eq!(OFFSETS.map(|key| r.u32(b + key)), [0; 3]);
            assert_eq!(queue.take(r), None);
        });
    }
}
