//! Only the simulation thread produces rows. A slow disk may fill the
//! bounded queue. Refuse further input and still save the entire accepted
//! prefix. The consumer keeps ownership of its slot through the flush.
#![forbid(unsafe_code)]
#[cfg(any(test, not(feature = "module-tests")))]
pub mod choice;
use crate::{
    exclusive::State,
    replay::{LINE, output::Output},
};
use core::{
    fmt,
    sync::atomic::{AtomicBool, AtomicUsize, Ordering},
};

pub const SLOTS: usize = 2048;
pub const BATCH: usize = 64;

#[derive(Debug, PartialEq, Eq)]
#[repr(C)]
pub struct Report {
    pub rows: u32,
    pub bytes: u32,
    pub failed: i32,
}

#[derive(Debug, PartialEq, Eq)]
pub enum Drain {
    Empty,
    Written,
    Done,
    Failed,
}

pub struct Queue<const N: usize> {
    rows: [State<[u8; LINE]>; N],
    ledger: State<Ledger>,
    next: AtomicUsize,
    oldest: AtomicUsize,
    active: AtomicBool,
    failed: AtomicBool,
}

impl<const N: usize> Queue<N> {
    pub const fn new() -> Self {
        assert!(N > 1 && N <= SLOTS);
        Self {
            rows: [const { State::new([0; LINE]) }; N],
            ledger: State::new(Ledger::empty()),
            next: AtomicUsize::new(0),
            oldest: AtomicUsize::new(0),
            active: AtomicBool::new(false),
            failed: AtomicBool::new(false),
        }
    }

    /// The previous worker must have joined before starting a new file.
    /// No slot needs clearing. The next publication writes its own NUL.
    pub fn begin(&self) {
        self.ledger.try_with(|l| *l = Ledger::empty()).unwrap();
        self.next.store(0, Ordering::Relaxed);
        self.oldest.store(0, Ordering::Relaxed);
        self.failed.store(false, Ordering::Relaxed);
        self.active.store(true, Ordering::Release);
    }

    pub fn fail(&self) {
        self.failed.store(true, Ordering::Release);
    }

    pub fn finish(&self) {
        self.active.store(false, Ordering::Release);
    }

    /// Publish only once the checksum, fields and ledger entry are complete.
    /// A failed submission returns the first rejected row number exactly once.
    pub fn send(&self, kind: u8, fields: fmt::Arguments<'_>) -> Result<bool, u32> {
        if !self.active.load(Ordering::Acquire) || self.failed.load(Ordering::Acquire) {
            return Ok(false);
        }
        self.ledger
            .try_with(|ledger| {
                let slot = self.next.load(Ordering::Relaxed);
                let next = (slot + 1) % N;
                if next == self.oldest.load(Ordering::Acquire)
                    || !self.rows[slot]
                        .try_with(|row| ledger.enqueue(kind, fields, row))
                        .unwrap()
                {
                    self.fail();
                    return Err(ledger.rows);
                }
                self.next.store(next, Ordering::Release);
                Ok(true)
            })
            .unwrap()
    }

    /// Read active before next. Seeing the final wake must also expose
    /// any last row published immediately before the shutdown signal.
    pub fn consume(&self, write: impl FnOnce(&[u8; LINE], bool) -> bool) -> Drain {
        let slot = self.oldest.load(Ordering::Relaxed);
        let closing = !self.active.load(Ordering::Acquire);
        if slot == self.next.load(Ordering::Acquire) {
            return if closing { Drain::Done } else { Drain::Empty };
        }
        if !self.rows[slot]
            .try_with(|row| write(row, slot.is_multiple_of(BATCH)))
            .unwrap()
        {
            self.fail();
            return Drain::Failed;
        }
        self.oldest.store((slot + 1) % N, Ordering::Release);
        Drain::Written
    }

    /// Pass a length only after joining a failed writer. In particular a
    /// short write counts as bytes on disk but never as a complete row.
    pub fn report(&self, length: Option<u32>) -> Report {
        self.ledger
            .try_with(|l| {
                if let Some(len) = length {
                    l.reconcile(len);
                }
                Report {
                    rows: l.rows,
                    bytes: l.bytes,
                    failed: self.failed.load(Ordering::Acquire).into(),
                }
            })
            .unwrap()
    }

    #[cfg(all(feature = "module-tests", not(test)))]
    pub fn simulate_prefix(&self, bytes: u32) {
        self.ledger
            .try_with(|l| {
                assert_eq!(l.rows, 0);
                l.bytes = bytes;
            })
            .unwrap()
    }

    #[cfg(all(feature = "module-tests", not(test)))]
    pub fn positions(&self) -> (usize, usize) {
        (
            self.next.load(Ordering::Acquire),
            self.oldest.load(Ordering::Acquire),
        )
    }
}

// The disk thread can be one flush and a full queue behind the game.
// Track those end offsets so a failed final flush reports only complete
// rows, while still reporting every byte that reached the file.
const ENDS: usize = SLOTS + BATCH;

struct Ledger {
    pub rows: u32,
    pub bytes: u32,
    ends: [u32; ENDS],
}

impl Ledger {
    const fn empty() -> Self {
        Self {
            rows: 0,
            bytes: 0,
            ends: [0; ENDS],
        }
    }

    fn enqueue(&mut self, kind: u8, fields: fmt::Arguments<'_>, dst: &mut [u8; LINE]) -> bool {
        let mut out = Output {
            rows: self.rows,
            bytes: self.bytes as usize,
        };
        if out
            .push(kind, fields, &mut |row| {
                dst[..row.len()].copy_from_slice(row);
                dst[row.len()] = 0;
                true
            })
            .is_none()
        {
            return false;
        }
        self.ends[self.rows as usize % ENDS] = out.bytes as u32;
        self.rows = out.rows;
        self.bytes = out.bytes as u32;
        true
    }

    pub fn reconcile(&mut self, length: u32) {
        self.bytes = length;
        while self.rows > 0 && self.ends[(self.rows - 1) as usize % ENDS] > length {
            self.rows -= 1;
        }
    }
}

#[cfg(test)]
mod ledger_tests {
    use super::*;
    use crate::replay::MAX_FILE;
    #[test]
    fn failed_enqueue_publishes_neither_counter_nor_buffer() {
        let mut out = Ledger::empty();
        let mut buf = [0xaa; LINE];
        // Nine bytes for the checksum, six for "S n=0 ", newline and NUL.
        let max = LINE - 17;
        assert!(!out.enqueue(b'S', format_args!("{}", "x".repeat(max + 1)), &mut buf));
        assert_eq!(buf, [0xaa; LINE]);
        assert_eq!((out.rows, out.bytes), (0, 0));
        assert!(out.enqueue(b'S', format_args!("{}", "x".repeat(max)), &mut buf));
        assert_eq!(&buf[LINE - 2..], b"\n\0");
        assert_eq!((out.rows, out.bytes), (1, (LINE - 1) as u32));
        let before = buf;
        out.bytes = MAX_FILE as u32;
        assert!(!out.enqueue(b'S', format_args!("{}", "seed=0"), &mut buf));
        assert_eq!((out.rows, out.bytes), (1, MAX_FILE as u32));
        assert_eq!(buf, before);
    }

    #[test]
    fn a_short_write_after_wrap_counts_the_partial_line_in_bytes_only() {
        let mut out = Ledger::empty();
        let mut buf = [0; LINE];
        let mut flushed = 0;
        for i in 0..ENDS * 3 {
            assert!(out.enqueue(b'S', format_args!("{}", "seed=7"), &mut buf));
            if i == ENDS * 2 {
                flushed = out.bytes;
            }
        }
        out.reconcile(flushed + 6);
        assert_eq!(out.rows, (ENDS * 2 + 1) as u32);
        assert_eq!(out.bytes, flushed + 6);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::{ffi::CStr, thread};

    #[test]
    fn failed_submission_still_drains_the_accepted_prefix() {
        let q = Queue::<3>::new();
        assert_eq!(q.send(b'S', format_args!("seed=1")), Ok(false));
        q.begin();
        assert_eq!(q.send(b'S', format_args!("seed=1")), Ok(true));
        assert_eq!(q.send(b'S', format_args!("seed=2")), Ok(true));
        assert_eq!(q.send(b'S', format_args!("seed=3")), Err(2));
        assert_eq!(q.send(b'S', format_args!("seed=4")), Ok(false));
        q.finish();
        for n in 0..2 {
            assert_eq!(
                q.consume(|row, flush| {
                    assert_eq!(flush, n == 0);
                    assert!(
                        CStr::from_bytes_until_nul(row)
                            .unwrap()
                            .to_bytes()
                            .ends_with(format!("seed={}\n", n + 1).as_bytes())
                    );
                    true
                }),
                Drain::Written
            );
        }
        assert_eq!(q.consume(|_, _| panic!()), Drain::Done);
        assert_eq!(
            q.report(None),
            Report {
                rows: 2,
                bytes: 44,
                failed: 1
            }
        );
        q.begin();
        assert_eq!(
            q.report(None),
            Report {
                rows: 0,
                bytes: 0,
                failed: 0
            }
        );
        assert_eq!(q.consume(|_, _| panic!()), Drain::Empty);
    }

    #[test]
    fn a_slot_stays_busy_until_the_write_returns() {
        let q = Queue::<2>::new();
        q.begin();
        assert_eq!(q.send(b'S', format_args!("seed=1")), Ok(true));
        thread::scope(|s| {
            assert_eq!(
                q.consume(|_, _| {
                    assert_eq!(
                        s.spawn(|| q.send(b'S', format_args!("seed=2")))
                            .join()
                            .unwrap(),
                        Err(1)
                    );
                    false
                }),
                Drain::Failed
            );
        });
        assert_eq!(
            q.report(Some(6)),
            Report {
                rows: 0,
                bytes: 6,
                failed: 1
            }
        );
    }
}
