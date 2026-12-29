//! Record keys outlive individual allocations in recordings and spare
//! fields. Preserve their order even as the host moves backing memory.
//!
//! The first slab supplies small records. Subsequent slabs and large
//! records compete for the same first-fit range below drawing scratch.
use crate::records::{
    Records,
    storage::{DRAWING, FIRST_SLAB, PAGE},
};
const FIRST_RECORD: u32 = FIRST_SLAB + 0x1400;
const BUFFERS: u32 = 0x1090_0000;
const SLAB: u32 = 1024 * 1024;
const SMALL: u32 = 32768;
const BINS: usize = 39;
const DEDICATED: u32 = BINS as u32;
// The first four words of each block are the aligned payload size,
// live flag, reuse class and self key. The payload follows immediately.
const HEADER: u32 = 16;
const LIVE: u32 = 4;
const CLASS: u32 = 8;
const KEY: u32 = 12;
const MAX_PAYLOAD: u32 = 0xffff_ffe0;

pub trait Mapping {
    /// Back a free page range with zeroed storage without invoking gameplay.
    fn reserve(&self, base: u32, length: u32) -> bool;
    /// Release a region by its first page.
    fn release(&self, base: u32);
}

pub fn payload(bytes: u32) -> Option<u32> {
    (bytes <= MAX_PAYLOAD).then(|| (bytes.max(1) + 15) & !15)
}

pub fn prefixed(bytes: u32) -> Option<u32> {
    (1..=MAX_PAYLOAD - 4).contains(&bytes).then(|| bytes + 4)
}

/// Steps of 16 bytes through 128, then four classes per doubling.
fn size_class(total: u32) -> (usize, u32) {
    debug_assert!((32..=SMALL).contains(&total));
    let mut stride = 32;
    let mut step = 16;
    let mut index = 0;
    while total > stride {
        if stride == 8 * step {
            step *= 2;
        }
        stride += step;
        index += 1;
    }
    (index, stride)
}

fn region(r: Records<'_>, pages: &impl Mapping, bytes: u32) -> Option<u32> {
    let length = bytes.next_multiple_of(PAGE);
    let mut start = BUFFERS;
    let mut cursor = start;
    while start <= DRAWING - length {
        let span = r.remaining(cursor);
        if span == 0 {
            cursor += PAGE;
            if cursor - start == length {
                return pages.reserve(start, length).then_some(start);
            }
        } else {
            // Skip the occupied region and discard the short gap before it.
            cursor += span.next_multiple_of(PAGE);
            start = cursor;
        }
    }
    None
}

pub struct Heap {
    free: [u32; BINS],
    cursor: u32,
    limit: u32,
}

impl Heap {
    pub const fn empty() -> Self {
        Self {
            free: [0; BINS],
            cursor: 0,
            limit: 0,
        }
    }

    fn small(
        &mut self,
        r: Records<'_>,
        pages: &impl Mapping,
        index: usize,
        stride: u32,
    ) -> Option<u32> {
        let start = self.free[index];
        if start != 0 {
            self.free[index] = r.u32(start + HEADER);
            return Some(start);
        }
        if stride > self.limit - self.cursor {
            if self.limit == 0 {
                if !pages.reserve(FIRST_SLAB, SLAB) {
                    return None;
                }
                self.cursor = FIRST_RECORD;
                self.limit = FIRST_SLAB + SLAB;
            } else {
                self.cursor = region(r, pages, SLAB)?;
                self.limit = self.cursor + SLAB;
            }
        }
        let start = self.cursor;
        self.cursor += stride;
        Some(start)
    }

    pub fn allocate(&mut self, r: Records<'_>, pages: &impl Mapping, bytes: u32) -> Option<u32> {
        let size = payload(bytes)?;
        if size > DRAWING - HEADER {
            return None;
        }
        let total = size + HEADER;
        let (start, class) = if total <= SMALL {
            let (index, stride) = size_class(total);
            (self.small(r, pages, index, stride)?, index as u32)
        } else {
            (region(r, pages, total)?, DEDICATED)
        };
        r.set_u32(start, size);
        r.set_u32(start + LIVE, 1);
        r.set_u32(start + CLASS, class);
        r.set_u32(start + KEY, start);
        Some(start + HEADER)
    }

    pub fn release(&mut self, r: Records<'_>, pages: &impl Mapping, address: u32) {
        if !(FIRST_RECORD + HEADER..DRAWING).contains(&address) || !address.is_multiple_of(16) {
            return;
        }
        let start = address - HEADER;
        if !r.readable(start, HEADER as usize + 4)
            || r.u32(start + KEY) != start
            || r.u32(start + LIVE) != 1
        {
            return;
        }
        let class = r.u32(start + CLASS);
        let size = r.u32(start);
        if size < 16 || !size.is_multiple_of(16) || !r.readable(address, size as usize) {
            return;
        }
        if class == DEDICATED {
            if start < BUFFERS || !start.is_multiple_of(PAGE) || size <= SMALL - HEADER {
                return;
            }
            pages.release(start);
        } else if size <= SMALL - HEADER && size_class(size + HEADER).0 as u32 == class {
            r.set_u32(start + LIVE, 0);
            let head = &mut self.free[class as usize];
            r.set_u32(address, *head);
            *head = start;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    use core::cell::Cell;

    struct TestPages(Cell<u32>);
    impl Mapping for TestPages {
        fn reserve(&self, base: u32, length: u32) -> bool {
            assert!(base.is_multiple_of(PAGE) && length.is_multiple_of(PAGE));
            self.0.set(base);
            true
        }
        fn release(&self, _: u32) {
            panic!("unexpected page release")
        }
    }

    #[test]
    fn small_classes_cover_the_full_range_once() {
        let mut last = (0, 32);
        for size in 32..=SMALL {
            let (index, stride) = size_class(size);
            assert!(index < BINS && stride >= size);
            if size > last.1 {
                assert_eq!(index, last.0 + 1);
                assert_eq!(size - 1, last.1);
                last = (index, stride);
            }
            assert_eq!(last, (index, stride));
        }
        assert_eq!(last, (BINS - 1, SMALL));
    }

    #[test]
    fn failed_releases_cannot_recycle_another_records_header() {
        fixture(FIRST_SLAB, SLAB as usize, |r| {
            let pages = TestPages(Cell::new(0));
            let mut heap = Heap::empty();
            let first = heap.allocate(r, &pages, 35).unwrap();
            assert_eq!(first, FIRST_RECORD + HEADER);
            let next = heap.allocate(r, &pages, 36).unwrap();
            heap.release(r, &pages, first + 16);
            heap.release(r, &pages, first + 4);
            heap.release(r, &pages, 0);
            heap.release(r, &pages, BUFFERS + HEADER);
            heap.release(r, &pages, first);
            heap.release(r, &pages, next);
            heap.release(r, &pages, next);
            assert_eq!(heap.allocate(r, &pages, 48), Some(next));
            assert_eq!(heap.allocate(r, &pages, 48), Some(first));
            assert_eq!(heap.allocate(r, &pages, 48), Some(next + 64));
            assert_eq!(heap.allocate(r, &pages, u32::MAX), None);
            assert_eq!(heap.allocate(r, &pages, DRAWING - HEADER), None);
        });
    }

    #[test]
    fn first_fit_skips_a_short_gap_and_all_its_following_pages() {
        fixture(BUFFERS + 2 * PAGE, (2 * PAGE + 1) as usize, |r| {
            let pages = TestPages(Cell::new(0));
            assert_eq!(region(r, &pages, 2 * PAGE), Some(BUFFERS));
            assert_eq!(region(r, &pages, 2 * PAGE + 1), Some(BUFFERS + 5 * PAGE));
        });
        assert_eq!(prefixed(0), None);
        assert_eq!(prefixed(MAX_PAYLOAD - 4), Some(MAX_PAYLOAD));
        assert_eq!(prefixed(MAX_PAYLOAD - 3), None);
    }
}
