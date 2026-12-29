//! Free intervals stay in ascending order. Low allocations start at the
//! cursor and wrap once. High allocations search backwards just before it.
//! Keeping the old cursor on a high allocation is observable on the next
//! small actor that overflows its fixed pool.
use super::{Records, Storage};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
struct Span {
    start: u32,
    end: u32,
}

pub(super) struct Holes {
    table: u32,
    bytes: u32,
    count: u32,
    cursor: u32,
}

impl Holes {
    pub const fn empty() -> Self {
        Self::new(0, 0)
    }
    pub const fn new(table: u32, bytes: u32) -> Self {
        Self {
            table,
            bytes,
            count: 0,
            cursor: 0,
        }
    }
    pub fn reset(&mut self, r: Records<'_>, base: u32, capacity: u32) {
        self.cursor = 0;
        self.count = 1;
        r.set_u32(self.table, base);
        self.put(
            r,
            0,
            Span {
                start: base,
                end: base + capacity,
            },
        );
        r.set_u32(self.table + 12, base + capacity);
    }
    pub fn release(&self, storage: &impl Storage) {
        storage.release(self.table);
    }
    pub fn crowded(&self) -> bool {
        // Effects respond to fragmentation, regardless of bytes free.
        self.count >= 193
    }

    /// The two outer words mark the complete address range. They never
    /// take part in the fit search, even if the first or last span is free.
    fn entry(&self, index: u32) -> u32 {
        self.table + 4 + 8 * index
    }
    fn get(&self, r: Records<'_>, index: u32) -> Span {
        let at = self.entry(index);
        Span {
            start: r.u32(at),
            end: r.u32(at + 4),
        }
    }
    fn put(&self, r: Records<'_>, index: u32, span: Span) {
        let at = self.entry(index);
        r.set_u32(at, span.start);
        r.set_u32(at + 4, span.end);
    }
    fn remove(&mut self, r: Records<'_>, index: u32) {
        let at = self.entry(index);
        let end = self.entry(self.count) + 4;
        r.copy(at + 8, at, (end - at - 8) as usize);
        self.count -= 1;
        if self.cursor > index {
            self.cursor -= 1;
        }
    }
    fn insert(&mut self, r: Records<'_>, storage: &impl Storage, index: u32, span: Span) {
        if 8 * (self.count + 2) > self.bytes {
            // The original directory fits 257 holes. A highly fragmented
            // custom mission can grow it without relocating any actor.
            let bytes = self.bytes * 2;
            let table = storage.reserve(bytes);
            if table == 0 {
                return;
            } // Unavailable space returns on the next reset.
            r.copy(self.table, table, self.bytes as usize);
            storage.release(self.table);
            self.table = table;
            self.bytes = bytes;
        }
        let at = self.entry(index);
        let end = self.entry(self.count) + 4;
        r.copy(at, at + 8, (end - at) as usize);
        self.put(r, index, span);
        self.count += 1;
        if self.cursor >= index {
            self.cursor += 1;
        }
    }
    pub fn reserve(&mut self, r: Records<'_>, bytes: u32, high: bool) -> Option<u32> {
        let fits = |i: &u32| {
            let span = self.get(r, *i);
            span.end - span.start >= bytes
        };
        let index = if high {
            (0..self.cursor)
                .rev()
                .chain((self.cursor..self.count).rev())
                .find(fits)?
        } else {
            (self.cursor..self.count).chain(0..self.cursor).find(fits)?
        };
        let mut span = self.get(r, index);
        let start = if high {
            span.end -= bytes;
            span.end
        } else {
            self.cursor = index;
            let start = span.start;
            span.start += bytes;
            start
        };
        if span.start == span.end && self.count > 1 {
            self.remove(r, index);
        } else {
            self.put(r, index, span);
        }
        Some(start)
    }

    /// Find the first span to the right of a still occupied record.
    fn right(&self, r: Records<'_>, start: u32) -> u32 {
        let (mut lo, mut hi) = (0, self.count);
        while lo < hi {
            let mid = (lo + hi) / 2;
            if self.get(r, mid).start <= start {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        lo
    }
    pub fn restore(&mut self, r: Records<'_>, storage: &impl Storage, start: u32, bytes: u32) {
        let end = start + bytes;
        let i = self.right(r, start);
        let left = (i > 0)
            .then(|| self.get(r, i - 1))
            .filter(|span| span.end == start);
        let right = (i < self.count)
            .then(|| self.get(r, i))
            .filter(|span| span.start == end);
        match (left, right) {
            (Some(l), Some(h)) => {
                self.put(
                    r,
                    i - 1,
                    Span {
                        start: l.start,
                        end: h.end,
                    },
                );
                // The merged interval begins one place earlier.
                if self.cursor == i {
                    self.cursor -= 1;
                }
                self.remove(r, i);
            }
            (Some(l), None) => self.put(
                r,
                i - 1,
                Span {
                    start: l.start,
                    end,
                },
            ),
            (None, Some(h)) => self.put(r, i, Span { start, end: h.end }),
            (None, None) => self.insert(r, storage, i, Span { start, end }),
        }
    }
}
