//! Looking back during playback never changes the input stream. Keep a
//! compact clock index for five seconds beyond the ten-second image cache.
//! Pause can then restart at an exact input even after image eviction.
#![forbid(unsafe_code)]
use super::{Details, MARKS, Mark, NOTE, Point};

const BACK: u64 = 5 * 300;

// Keep enough input time to rewind from the oldest retained picture.
const CAPACITY: usize = (super::transport::RETAIN + BACK) as usize + 1;

#[repr(C)]
pub struct History {
    pictures: [Point; CAPACITY],
    first: u32,
    count: u32,
    latest: u32,
    previous: u32,
}

impl History {
    pub const fn new() -> Self {
        Self {
            pictures: [Point {
                tick: 0,
                elapsed: 0,
            }; CAPACITY],
            first: 0,
            count: 0,
            latest: 0,
            previous: 0,
        }
    }

    pub fn last(&self) -> Option<Point> {
        let tail = self.count.checked_sub(1)?;
        Some(Point {
            tick: self.latest,
            elapsed: self.pictures[self.index(tail)].elapsed,
        })
    }

    pub fn latest(&self) -> u32 {
        self.latest
    }
    pub fn previous(&self) -> u32 {
        self.previous
    }

    fn index(&self, n: u32) -> usize {
        (self.first as usize + n as usize) % CAPACITY
    }

    pub fn remember(&mut self, picture: Point) {
        if picture.tick <= self.latest {
            return;
        }
        self.previous = self.latest;
        self.latest = picture.tick;
        // Stepping can visit a second picture at the same clock reading.
        // Rewinding by time always picks the first one.
        if self.count > 0 && picture.elapsed <= self.pictures[self.index(self.count - 1)].elapsed {
            return;
        }
        // Keep a predecessor even across a single very long input gap.
        while self.count > 1 {
            let second = self.index(1);
            if picture
                .elapsed
                .saturating_sub(self.pictures[second].elapsed)
                < CAPACITY as u64 - 1
            {
                break;
            }
            self.first = second as u32;
            self.count -= 1;
        }
        // The monotonic integer clock and expiry rule give an upper
        // bound of one entry per clock unit plus a predecessor.
        let tail = self.index(self.count);
        self.pictures[tail] = picture;
        self.count += 1;
    }

    pub fn back(&self, now: Point) -> Point {
        let mut candidate = Point::default();
        for n in 0..self.count {
            let p = self.pictures[self.index(n)];
            if p.tick >= now.tick || p.elapsed > now.elapsed {
                break;
            }
            if candidate.tick != 0 && now.elapsed - p.elapsed < BACK {
                break;
            }
            candidate = p;
        }
        candidate
    }
}

pub fn picture_due(tick: u32, target: u32, exact: bool) -> bool {
    target != 0 && (tick == target || (!exact && tick > target))
}

impl Mark {
    // A mark written during setup shares the first drawable input.
    fn displayed_tick(&self) -> u32 {
        self.tick.max(1)
    }
}

#[derive(Default)]
pub struct Bookmarks<'a> {
    pub note: Option<&'a [u8; NOTE + 1]>,
    pub next_row: u32,
}

impl Details {
    pub fn mark_tick(&self, row: u32) -> u32 {
        if row == 0 || row > self.count {
            return 0;
        }
        self.marks
            .get(row as usize - 1)
            .map_or(0, Mark::displayed_tick)
    }

    /// The browser owns the unsaved edits. A restarted viewer receives
    /// another copy in time order. Original marks precede new ties.
    pub fn merge(&mut self, edits: &[Mark]) -> bool {
        if edits.is_empty() {
            return true;
        }
        let mut end = self.count as usize;
        if self.count != self.total || end > MARKS || edits.len() > MARKS - end {
            return false;
        }
        for mark in edits {
            let pos = self.marks[..end]
                .iter()
                .rposition(|old| old.tick <= mark.tick)
                .map_or(0, |i| i + 1);
            self.marks.copy_within(pos..end, pos + 1);
            self.marks[pos] = *mark;
            end += 1;
        }
        self.count = end as u32;
        self.total = self.count;
        true
    }

    /// An exact selection includes blank rows. Free pause prefers the
    /// last note at the current tick. The next stop prefers the first
    /// annotated row at the next tick.
    pub fn bookmarks(&self, tick: u32, selected: u32) -> Bookmarks<'_> {
        let mut found = Bookmarks::default();
        let mut next = None;
        for (i, mark) in self.marks.iter().take(self.count as usize).enumerate() {
            let row = i as u32 + 1;
            if mark.tick <= tick {
                if (selected == 0 || selected == row)
                    && mark.displayed_tick() == tick
                    && mark.text[0] != 0
                    && mark.text[NOTE] == 0
                {
                    found.note = Some(&mark.text);
                }
            } else {
                if let Some(first) = next {
                    if first != mark.tick {
                        break;
                    }
                } else {
                    next = Some(mark.tick);
                    found.next_row = row;
                }
                if mark.text[0] != 0 {
                    found.next_row = row;
                    break;
                }
            }
        }
        found
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn rewind_uses_the_first_picture_but_step_uses_the_last_tick() {
        let mut history = History {
            pictures: [Point::default(); CAPACITY],
            first: 0,
            count: 0,
            latest: 0,
            previous: 0,
        };
        for tick in 1..=16_000 {
            let at = Point {
                tick,
                elapsed: u64::from(tick / 2),
            };
            history.remember(at);
            history.remember(at);
            if tick > 3_002 {
                assert_eq!(history.back(at).tick, (tick / 2 - BACK as u32) * 2);
            }
            assert_eq!(history.previous, tick - 1);
        }
        let far = Point {
            tick: 42_000,
            elapsed: 1_000_000,
        };
        history.remember(far);
        assert_eq!(history.back(far).tick, 16_000);
        assert!(!picture_due(16_000, 15_999, true));
        assert!(picture_due(16_000, 15_999, false));
    }
    #[test]
    fn same_tick_edits_survive_restart_and_blank_selection() {
        let empty = Mark {
            tick: 0,
            elapsed: 0,
            text: [0; NOTE + 1],
        };
        let mut d = Details {
            ticks: 4,
            custom_bytes: 0,
            elapsed: 4,
            count: 0,
            total: 0,
            marks: [empty; MARKS],
        };
        let label = |tick, letter| {
            // Copy the whole mark. Using `..empty` here crashes rustc 1.93.1.
            let mut m = empty;
            m.tick = tick;
            m.text[0] = letter;
            m
        };
        assert!(d.merge(&[label(3, b'C'), label(1, b'A'), label(1, 0)]));
        assert!(d.merge(&[label(1, b'B'), label(3, b'D'), empty]));
        assert_eq!(d.mark_tick(0), 0);
        assert_eq!(d.mark_tick(1), 1);
        assert_eq!(d.mark_tick(7), 0);
        assert_eq!(d.bookmarks(1, 0).note.unwrap()[0], b'B');
        assert_eq!(d.bookmarks(1, 2).note.unwrap()[0], b'A');
        assert!(d.bookmarks(1, 3).note.is_none());
        assert_eq!(d.bookmarks(1, 3).next_row, 5);
        assert_eq!(d.bookmarks(3, 5).note.unwrap()[0], b'C');
        d.total += 1;
        assert!(!d.merge(&[empty]));
        assert_eq!(d.count, 6);
    }
}
