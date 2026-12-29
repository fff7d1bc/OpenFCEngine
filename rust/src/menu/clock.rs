//! Three or six ammunition pictures subtract the same elapsed time from
//! one countdown in list order. Keep presentation work between samples.
//! Sleeping after the closing sample contributes to the next tick.
use super::Records;

const REMAINING: u32 = 0x4876a8;
const PERIOD: u32 = 66;

pub(super) fn advance(r: Records<'_>, elapsed: u32) -> bool {
    let next = r.u32(REMAINING).wrapping_sub(elapsed);
    // Zero retains the old picture. A late visit advances only once per row.
    let expired = (next as i32) < 0;
    r.set_u32(REMAINING, if expired { PERIOD } else { next });
    expired
}

#[derive(Default)]
struct Pace {
    remaining: u32,
    picture: u32,
    changed: u32,
}
impl Pace {
    fn picture_wait(&self, remaining: u32, begin: u32, action: u32) -> bool {
        action == 0
            && remaining != self.remaining
            && (remaining > self.remaining || begin.wrapping_sub(self.picture) < 16)
    }
    fn observe(&mut self, remaining: u32, begin: u32, end: u32) {
        if remaining > self.remaining {
            self.picture = begin;
        }
        if remaining != self.remaining {
            self.changed = end;
        }
        self.remaining = remaining;
    }
    // Six rows can cross twelve counts during a two-millisecond wait.
    // Stop polling if the panel became hidden while near expiration.
    fn expiring(&self, end: u32) -> bool {
        self.remaining < 12 && end.wrapping_sub(self.changed) < 4
    }
}

pub fn wait(
    r: Records<'_>,
    now: impl Fn() -> u32,
    pump: impl Fn(),
    tick: impl Fn(u32) -> u32,
    sleep: impl Fn(),
) -> u32 {
    let mut pace = Pace::default();
    let mut last = now();
    loop {
        pump();
        let begin = now();
        let action = tick(begin.wrapping_sub(last));
        let remaining = r.u32(REMAINING);
        if pace.picture_wait(remaining, begin, action) {
            sleep();
        }
        let end = now();
        pace.observe(remaining, begin, end);
        if action != 0 {
            return action;
        }
        if last == begin && begin == end && !pace.expiring(end) {
            sleep();
        }
        last = end;
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    use core::cell::Cell;

    #[test]
    fn sample_boundaries_and_wrap() {
        let first = u32::MAX - 7;
        let mut pace = Pace {
            remaining: 1,
            ..Pace::default()
        };
        for action in [0, 1, 256] {
            assert_eq!(pace.picture_wait(66, first, action), action == 0);
        }
        pace.observe(66, first, first + 5);
        for elapsed in 0..=18 {
            let time = first.wrapping_add(elapsed);
            assert!(!pace.picture_wait(66, time, 0));
            assert!(!pace.picture_wait(60, time, 1));
            assert_eq!(pace.picture_wait(60, time, 0), elapsed < 16);
        }
        for n in 0..=66 {
            let mut p = Pace {
                remaining: 67,
                ..Pace::default()
            };
            p.observe(n, first, first + 6);
            for age in 0..10 {
                let end = (first + 6).wrapping_add(age);
                p.observe(n, end, end);
                assert_eq!(p.expiring(end), n < 12 && age < 4);
            }
        }
        fixture(0x480000, 65536, |r| {
            let now = Cell::new(u32::MAX - 1);
            let count = Cell::new(0);
            let sleeps = Cell::new(0);
            let action = wait(
                r,
                || now.get(),
                || {},
                |elapsed| {
                    let i = count.get();
                    assert_eq!(elapsed, [0, 0, 1][i]);
                    count.set(i + 1);
                    r.set_u32(REMAINING, 66);
                    if i == 0 {
                        now.set(now.get().wrapping_add(4));
                    }
                    if i == 2 { 256 } else { 0 }
                },
                || {
                    sleeps.set(sleeps.get() + 1);
                    now.set(now.get().wrapping_add(1));
                },
            );
            assert_eq!((action, sleeps.get()), (256, 2));
        });
    }

    #[test]
    fn icons_take_turns_through_host_waits() {
        fixture(0x480000, 65536, |r| {
            for (start, elapsed, mask) in [(5, 53, 5), (5, 66, 5), (66, 66, 2), (66, 67, 7)] {
                r.set_u32(REMAINING, start);
                let mut actual = 0;
                for i in 0..3 {
                    if advance(r, elapsed) {
                        actual |= 1 << i;
                    }
                }
                assert_eq!(actual, mask);
            }
            for rows in [3, 6] {
                for initial in 0..=66 {
                    let mut time = u32::MAX - 17;
                    let mut pace = Pace {
                        remaining: initial,
                        picture: time,
                        changed: time,
                    };
                    r.set_u32(REMAINING, initial);
                    let mut advances = 0;
                    for i in 0..2200 {
                        let delta = if pace.expiring(time) { 1 } else { 1 + i % 2 };
                        let begin = time.wrapping_add(delta);
                        let mut drew = false;
                        for slot in 0..rows {
                            if advance(r, delta) {
                                assert!(!drew);
                                assert_eq!(slot, (initial + advances) % rows);
                                drew = true;
                                advances += 1;
                            }
                        }
                        let remaining = r.u32(REMAINING);
                        let wait = pace.picture_wait(remaining, begin, 0);
                        time = begin.wrapping_add(4 * u32::from(drew) + u32::from(wait));
                        pace.observe(remaining, begin, time);
                        if advances == rows * 16 {
                            break;
                        }
                    }
                    assert_eq!(advances, rows * 16);
                }
            }
        });
    }
}
