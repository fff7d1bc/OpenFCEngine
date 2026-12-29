//! Timers are signed halfwords. The delay accepts zero, other timers
//! start positive, and expiry tests the stored low half after subtraction.
use super::{
    AT_LAST_REPEAT, ATTACHMENT, AUXILIARY, BANK, DEFER, DEFINITION, DELAY, DELAY_DONE, FINAL_TIMER,
    FLAGS, LIMIT, MODE, POLICY, POLICY_HIGH, REMOVE, RENEW, REPEAT_TIMER, REPEATS, STOP,
    STOP_WITH_OWNER, SUCCESSOR, Services, World, links, period,
};
use crate::records::Records;

fn expired(r: Records<'_>, owner: u32, timer: u32, elapsed: u32) -> bool {
    let value = r.u16(owner + timer);
    if (value as i16) < i16::from(timer != DELAY) {
        return false;
    }
    let next = value.wrapping_sub(elapsed as u16);
    r.set_u16(owner + timer, next);
    next as i16 <= 0
}

fn advance_delay(r: Records<'_>, owner: u32, elapsed: u32) -> u8 {
    if r.u8(owner + POLICY_HIGH) & AT_LAST_REPEAT != 0
        || r.u8(owner + FLAGS) & DELAY_DONE != 0
        || !expired(r, owner, DELAY, elapsed)
    {
        return 0;
    }
    let mut id = r.u8(owner + SUCCESSOR);
    if id != 0 {
        let limit = r.u16(owner + LIMIT) as i16;
        if limit > 0 {
            r.set_u16(owner + LIMIT, (limit - 1) as u16);
        }
        // One consumes the delay but leaves the successor in place.
        if limit == 1 {
            id = 0;
        } else {
            r.set_u8(owner + SUCCESSOR, 0);
        }
    }
    r.set_u8(owner + FLAGS, r.u8(owner + FLAGS) | DELAY_DONE);
    id
}

fn repeat(r: Records<'_>, owner: u32, mut successor: u8) -> u8 {
    let def = r.u32(owner + DEFINITION);
    r.set_u16(owner + REPEAT_TIMER, period(r.u16(def + 42) as i16));
    let count = r.u8(owner + REPEATS) as i8;
    if count > 0 {
        r.set_u8(owner + REPEATS, (count - 1) as u8);
        if count == 1 {
            r.set_u8(owner + REPEATS, u8::MAX);
            if r.u8(owner + POLICY_HIGH) & AT_LAST_REPEAT != 0 {
                successor = r.u8(owner + SUCCESSOR);
                r.set_u8(owner + SUCCESSOR, 0);
                r.set_u8(owner + FLAGS, r.u8(owner + FLAGS) | DELAY_DONE);
                r.set_u16(owner + DELAY, u16::MAX);
            }
        }
    }
    if r.u8(owner + REPEATS) as i8 >= 0 {
        r.set_u8(owner + FLAGS, r.u8(owner + FLAGS) | RENEW);
    }
    successor
}

fn stop_policy(policy: u8, mode: u8) -> Option<bool> {
    let forced = policy & STOP_WITH_OWNER != 0;
    (forced || mode & STOP != 0).then_some(forced)
}

fn may_defer(count: u8, delay: i16) -> bool {
    count as i8 >= 0 || delay > 0
}

fn deferred_done(count: u8, delay: i16) -> bool {
    count == u8::MAX || delay <= 0
}

impl<H: Services> World<'_, H> {
    pub(super) fn stop(&self, owner: u32) {
        let r = self.r;
        self.notify(owner, 7);
        r.set_u8(owner + REPEATS, u8::MAX);
        r.set_u16(owner + DELAY, u16::MAX);
        r.set_u16(owner + REPEAT_TIMER, 0);
        r.set_u8(owner + SUCCESSOR, 0);
        r.set_u8(owner + FLAGS, r.u8(owner + FLAGS) | DELAY_DONE);
    }

    fn stopped_with_owner(&self, owner: u32) -> bool {
        let r = self.r;
        let link = r.u32(owner + ATTACHMENT);
        if link == 0
            || links::model(r, link) != 0
            || r.u8(link + links::FLAGS) & links::DETACHED == 0
        {
            return false;
        }
        let Some(forced) = stop_policy(r.u8(owner + POLICY_HIGH), r.u8(owner + MODE)) else {
            return false;
        };
        self.stop(owner);
        if forced {
            r.set_u8(owner + FLAGS, r.u8(owner + FLAGS) | REMOVE);
        }
        true
    }

    fn successor(&self, owner: u32, id: u8, renewal: bool) {
        let r = self.r;
        let bank = u32::from(r.u8(owner + MODE) & BANK != 0);
        let link = r.u32(owner + ATTACHMENT);
        let child = self.host.spawn(link, owner, id, 0, bank);
        if child == 0 {
            return;
        }
        r.set_u16(child + LIMIT, r.u16(owner + LIMIT));
        if renewal {
            r.set_u8(child + REPEATS, u8::MAX);
            r.set_u16(child + POLICY, r.u16(child + POLICY) & 0xf7ff);
            r.set_u16(child + REPEAT_TIMER, 0);
            r.set_u16(child + DELAY, u16::MAX);
            r.set_u8(child + FLAGS, r.u8(child + FLAGS) | DELAY_DONE);
        }
    }

    fn advance(&self, owner: u32, elapsed: u32) {
        let r = self.r;
        let mut id = advance_delay(r, owner, elapsed);
        let mut renewal = false;
        if r.u8(owner + FLAGS) & RENEW != 0 && id == 0 {
            if self.notify(owner, 1) != 1 {
                renewal = true;
                id = r.u8(r.u32(owner + DEFINITION) + 20);
            }
            r.set_u8(owner + FLAGS, r.u8(owner + FLAGS) & !RENEW);
        }
        // The last repeat can replace the selected ID without changing
        // the renewal policy chosen by the earlier notification.
        if expired(r, owner, REPEAT_TIMER, elapsed) {
            id = repeat(r, owner, id);
        }
        if expired(r, owner, FINAL_TIMER, elapsed) {
            self.notify(owner, 8);
        }
        if !self.stopped_with_owner(owner) && id != 0 {
            self.successor(owner, id, renewal);
        }
    }

    fn defer_removal(&self, owner: u32) {
        let r = self.r;
        let flags = r.u8(owner + FLAGS);
        if flags & REMOVE == 0 || !may_defer(r.u8(owner + REPEATS), r.u16(owner + DELAY) as i16) {
            return;
        }
        r.set_u8(owner + FLAGS, (flags & !REMOVE) | DEFER);
        if r.u8(r.u32(owner + DEFINITION) + 4) == 0x5d {
            let sprite = r.u32(owner + AUXILIARY);
            if sprite != 0 {
                self.host.remove_sprite(sprite);
                r.set_u32(owner + AUXILIARY, 0);
            }
        }
    }

    pub fn age(&self, owner: u32, elapsed: u32) -> bool {
        let r = self.r;
        let flags = r.u8(owner + FLAGS);
        if flags & REMOVE == 0 {
            if flags & DEFER != 0
                && deferred_done(r.u8(owner + REPEATS), r.u16(owner + DELAY) as i16)
            {
                r.set_u8(owner + FLAGS, flags | REMOVE);
            }
            self.advance(owner, elapsed);
        }
        self.defer_removal(owner);
        r.u8(owner + FLAGS) & REMOVE != 0
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    const A: u32 = 0x10000;

    #[test]
    fn countdown_checks_the_signed_low_half_once() {
        fixture(A, 64, |r| {
            for (timer, value, elapsed, stored, done) in [
                (FINAL_TIMER, 29, 28, 1, false),
                (FINAL_TIMER, 29, 29, 0, true),
                (FINAL_TIMER, 0, 1, 0, false),
                (DELAY, 0, 1, 65535, true),
                (DELAY, 65535, 1, 65535, false),
                (FINAL_TIMER, 1, 32770, 32767, false),
                (REPEAT_TIMER, 12, 65548, 0, true),
            ] {
                r.set_u16(A + timer, value);
                assert_eq!(expired(r, A, timer, elapsed), done);
                assert_eq!(r.u16(A + timer), stored);
            }
        });
    }

    #[test]
    fn only_a_limit_of_one_suppresses_the_successor() {
        fixture(A, 64, |r| {
            for limit in i16::MIN..=i16::MAX {
                r.set_u16(A + LIMIT, limit as u16);
                r.set_u8(A + FLAGS, 0);
                r.set_u8(A + SUCCESSOR, 9);
                assert_eq!(advance_delay(r, A, 0), if limit == 1 { 0 } else { 9 });
                assert_eq!(r.u16(A + LIMIT) as i16, limit - i16::from(limit > 0));
                assert_eq!(r.u8(A + SUCCESSOR), if limit == 1 { 9 } else { 0 });
                assert_eq!(r.u8(A + FLAGS), DELAY_DONE);
            }
        });
    }

    #[test]
    fn repeat_and_deferral_sample_the_count_differently() {
        fixture(A, 128, |r| {
            r.set_u32(A + DEFINITION, A + 64);
            for count in 0..=u8::MAX {
                r.set_u8(A + REPEATS, count);
                r.set_u8(A + FLAGS, 0);
                assert_eq!(repeat(r, A, 3), 3);
                let next = match count {
                    1 => 255,
                    2..=127 => count - 1,
                    _ => count,
                };
                assert_eq!(r.u8(A + REPEATS), next);
                assert_eq!(r.u8(A + FLAGS) & RENEW != 0, next < 128);
                for delay in -1..=1 {
                    assert_eq!(may_defer(count, delay), count < 128 || delay > 0);
                    assert_eq!(deferred_done(count, delay), count == 255 || delay <= 0);
                }
                for mode in 0..=u8::MAX {
                    let expected = if count & 16 != 0 {
                        Some(true)
                    } else if mode & 4 != 0 {
                        Some(false)
                    } else {
                        None
                    };
                    assert_eq!(stop_policy(count, mode), expected);
                }
            }
        });
    }
}
