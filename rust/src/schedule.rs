//! Script timers advance before selection. Mission rules run after both
//! views and the spawn pass. Their countdowns have different expiry rules.
#![forbid(unsafe_code)]
use crate::records::Records;
pub(crate) mod opening;
pub mod start;

pub(crate) const TIMERS: u32 = 0x511f88;
const TIMER_COUNT: u32 = 32;
const TABLE: u32 = 0x4a28d8;
const COUNT: u32 = 0x4a28dc;
const ROW_BYTES: u32 = 20;
const USES: u32 = 0;
const PERIOD: u32 = 4;
const COUNTDOWN: u32 = 8;
const CONDITION: u32 = 12;
const ACTION: u32 = 16;

// A zero elapsed step and a zero period can both cause stores that leave
// a word unchanged. Tests observe those accesses as well as final values.
pub trait Words {
    fn read(&self, key: u32) -> u32;
    fn write(&self, key: u32, value: u32);
    fn completed(&self, _row: u32, _action: u32) {}
}

impl Words for Records<'_> {
    fn read(&self, key: u32) -> u32 {
        self.u32(key)
    }
    fn write(&self, key: u32, value: u32) {
        self.set_u32(key, value);
    }
    fn completed(&self, row: u32, action: u32) {
        crate::mission::assault::complete(*self, row, action)
    }
}

fn timer(value: u32, elapsed: u32) -> Option<u32> {
    if value as i32 <= 0 {
        return None;
    }
    let left = value.wrapping_sub(elapsed);
    Some(if (left as i32) < 5 { 0 } else { left })
}

pub fn advance_timers(words: impl Words, elapsed: u32) {
    // Timer storage can overlap the pointer to the bank itself.
    let base = words.read(TIMERS);
    for slot in 0..TIMER_COUNT {
        let key = base + 4 * slot;
        if let Some(value) = timer(words.read(key), elapsed) {
            words.write(key, value);
        }
    }
}

fn service(words: &impl Words, row: u32, elapsed: u32, run: &mut impl FnMut(u32) -> u32) {
    if words.read(row + USES) == 0 {
        return;
    }
    let left = words.read(row + COUNTDOWN).wrapping_sub(elapsed);
    words.write(row + COUNTDOWN, left);
    if left as i32 >= 0 {
        return;
    }

    // Only one catch-up per update. Publish the reload before evaluating
    // the predicate, even if the resulting countdown is still negative.
    let period = words.read(row + PERIOD);
    words.write(row + COUNTDOWN, left.wrapping_add(period));
    if run(words.read(row + CONDITION)) == 0 {
        return;
    }
    // A predicate may replace the action, which can change its own uses.
    let action = words.read(row + ACTION);
    if run(action) != 0 {
        words.completed(row, action);
    }
    let uses = words.read(row + USES);
    if uses as i32 > 0 {
        words.write(row + USES, uses - 1);
    }
}

pub fn reset(r: Records<'_>) {
    r.set_u32(TABLE, 0);
    r.set_u32(COUNT, 0);
}

pub fn set_uses(r: Records<'_>, row: u32, command: u32, uses: u32) {
    if command == 126 {
        let start = r.u32(TABLE);
        r.set_u32(start.wrapping_add(row.wrapping_mul(ROW_BYTES)), uses);
    }
}

pub fn run_rules(words: impl Words, elapsed: u32, mut run: impl FnMut(u32) -> u32) {
    let mut count = words.read(COUNT) as i32;
    if count <= 0 {
        return;
    }
    let table = words.read(TABLE);
    let mut index = 0;
    while index < count {
        service(&words, table + ROW_BYTES * index as u32, elapsed, &mut run);
        // Keep the original table even if a script redirects future passes.
        count = words.read(COUNT) as i32;
        index += 1;
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    use Access::*;
    use std::cell::RefCell;

    #[derive(Debug, PartialEq, Eq)]
    enum Access {
        Read(u32),
        Write(u32, u32),
        Program(u32),
    }

    struct Trace<'a> {
        r: Records<'a>,
        log: RefCell<Vec<Access>>,
    }

    impl<'a> Trace<'a> {
        fn new(r: Records<'a>) -> Self {
            Self {
                r,
                log: RefCell::default(),
            }
        }
        fn record(&self, item: Access) {
            self.log.borrow_mut().push(item);
        }
    }

    impl Words for &Trace<'_> {
        fn read(&self, key: u32) -> u32 {
            self.record(Read(key));
            self.r.u32(key)
        }
        fn write(&self, key: u32, value: u32) {
            self.record(Write(key, value));
            self.r.set_u32(key, value);
        }
    }

    #[test]
    fn timer_cutoff_uses_the_signed_wrapped_difference() {
        for base in [0, 0x7fff0000, 0x80000000, 0xffff0000] {
            for elapsed in [0, 1, 4, 5, 8, 600, 0x7fffffff, 0x80000000, u32::MAX] {
                for n in 0..=u16::MAX {
                    let old = base + u32::from(n);
                    let left = (i64::from(old) - i64::from(elapsed)) as i32;
                    let live = (1..=0x7fffffff).contains(&old);
                    assert_eq!(
                        timer(old, elapsed),
                        live.then_some(if left < 5 { 0 } else { left as u32 })
                    );
                }
            }
        }
    }

    #[test]
    fn each_timer_store_immediately_follows_its_read() {
        fixture(0x510000, 0x10000, |r| {
            let bank = 0x512000;
            r.set_u32(TIMERS, bank);
            for (i, value) in [0, 1, u32::MAX, 4, 5, 6].into_iter().enumerate() {
                r.set_u32(bank + 4 * i as u32, value);
            }
            r.set_u32(bank + 120, 0x80000000);
            r.set_u32(bank + 124, 0x7fffffff);
            for (elapsed, mask) in [(0, 0x8000003au32), (1, 0x80000030), (u32::MAX, 0x20)] {
                if elapsed == u32::MAX {
                    r.set_u32(bank + 124, u32::MAX);
                }
                let trace = Trace::new(r);
                advance_timers(&trace, elapsed);
                let mut expected = vec![Read(TIMERS)];
                for slot in 0..32 {
                    let key = bank + slot * 4;
                    expected.push(Read(key));
                    if mask & (1 << slot) != 0 {
                        expected.push(Write(key, r.u32(key)));
                    }
                }
                assert_eq!(trace.log.into_inner(), expected);
            }
            assert_eq!(r.u32(bank + 20), 6);
            assert_eq!(r.u32(bank + 124), u32::MAX);
        });
    }

    const RULES: u32 = 0x4b0000;
    fn setup(r: Records<'_>, count: u32, rows: &[[u32; 5]]) {
        r.set_u32(TABLE, RULES);
        r.set_u32(COUNT, count);
        for (i, &word) in rows.iter().flatten().enumerate() {
            r.set_u32(RULES + 4 * i as u32, word);
        }
    }

    #[test]
    fn callbacks_redirect_action_and_extend_the_bound_table() {
        fixture(0x4a0000, 0x20000, |r| {
            setup(r, 1, &[[1, 0, 1, 11, 0], [0, 1, 0, 22, 0]]);
            let trace = Trace::new(r);
            let a = RULES;
            let b = a + ROW_BYTES;
            run_rules(&trace, 2, |p| {
                trace.record(Program(p));
                match p {
                    11 => {
                        r.set_u32(TABLE, 0);
                        r.set_u32(COUNT, 2);
                        r.set_u32(a + ACTION, 33);
                        0x80000000
                    }
                    33 => {
                        r.set_u32(a + USES, 4);
                        r.set_u32(b + USES, 1);
                        0
                    }
                    22 => {
                        r.set_u32(b + COUNTDOWN, 21);
                        0
                    }
                    _ => panic!(),
                }
            });
            assert_eq!(r.u32(b + COUNTDOWN), 21);
            assert_eq!(
                trace.log.into_inner(),
                [
                    Read(COUNT),
                    Read(TABLE),
                    Read(a),
                    Read(a + 8),
                    Write(a + 8, u32::MAX),
                    Read(a + 4),
                    Write(a + 8, u32::MAX),
                    Read(a + 12),
                    Program(11),
                    Read(a + 16),
                    Program(33),
                    Read(a),
                    Write(a, 3),
                    Read(COUNT),
                    Read(b),
                    Read(b + 8),
                    Write(b + 8, u32::MAX - 1),
                    Read(b + 4),
                    Write(b + 8, u32::MAX),
                    Read(b + 12),
                    Program(22),
                    Read(COUNT)
                ]
            );
        });
    }

    #[test]
    fn rule_commands_can_change_later_rows_during_the_same_pass() {
        fixture(0x4a0000, 0x20000, |r| {
            setup(r, 2, &[[1, 100, 0, 44, 55], [0, 1, 0, 9, 10]]);
            set_uses(r, 0, 125, 0);
            let mut visits = Vec::new();
            run_rules(r, 1, |program| {
                visits.push(program);
                if program == 55 {
                    set_uses(r, 1, 126, 4);
                }
                1
            });
            assert_eq!(visits, [44, 55, 9, 10]);
            assert_eq!(r.u32(RULES + ROW_BYTES + USES), 3);
        });
    }

    #[test]
    fn shortening_the_pass_keeps_the_current_action() {
        fixture(0x4a0000, 0x20000, |r| {
            setup(r, 2, &[[1, 100, 0, 44, 55], [1, 1, 0, 9, 10]]);
            let mut fired = false;
            run_rules(r, 1, |p| {
                match p {
                    44 => {
                        r.set_u32(COUNT, 0);
                        r.set_u32(RULES + USES, 0);
                    }
                    55 => fired = true,
                    _ => panic!(),
                }
                1
            });
            assert!(fired);
            assert_eq!(r.u32(RULES + USES), 0);
            assert_eq!(r.u32(RULES + COUNTDOWN), 99);
        });
    }

    #[test]
    fn a_rule_fires_once_only_after_crossing_below_zero() {
        fixture(0x4a0000, 0x20000, |r| {
            setup(r, u32::MAX, &[]);
            let trace = Trace::new(r);
            run_rules(&trace, 1, |_| panic!());
            assert_eq!(trace.log.into_inner(), [Read(COUNT)]);
            setup(r, 3, &[[0; 5], [1, 0, 8, 1, 55], [1, 0, 0x80000000, 1, 55]]);
            run_rules(r, 8, |_| panic!());
            assert_eq!(r.u32(RULES + 20 + COUNTDOWN), 0);
            assert_eq!(r.u32(RULES + 40 + COUNTDOWN), 0x7ffffff8);
            for (row, elapsed, expected, uses) in [
                ([u32::MAX, 3, 1, 1, 55], 8, 0xfffffffc, u32::MAX),
                ([1, 2, 0x7fffffff, 1, 55], u32::MAX, 0x80000002, 0),
            ] {
                setup(r, 1, &[row]);
                let mut calls = Vec::new();
                run_rules(r, elapsed, |p| {
                    calls.push(p);
                    1
                });
                assert_eq!(calls, [1, 55]);
                assert_eq!(r.u32(RULES + COUNTDOWN), expected);
                assert_eq!(r.u32(RULES + USES), uses);
            }
        });
    }
}
