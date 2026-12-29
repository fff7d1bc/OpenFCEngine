//! Rules for the update on which a player can return to play.
#![forbid(unsafe_code)]
use crate::mission::loadout;

#[derive(Debug, PartialEq, Eq)]
pub struct Countdown {
    pub remaining: u16,
    pub spent: bool,
}

pub fn countdown(prior: u16, elapsed: u32) -> Countdown {
    // A positive signed clock consumes this entire update. Overshoot is
    // stored in the low word even when the next update sees a negative clock.
    let spent = prior as i16 > 0;
    Countdown {
        remaining: if spent {
            prior.wrapping_sub(elapsed as u16)
        } else {
            prior
        },
        spent,
    }
}

pub fn pose(requested: i16) -> (u16, bool) {
    (requested.unsigned_abs(), requested < 0)
}

pub fn credit(source: u16, target: u16, single: bool) -> (u16, u16) {
    // The target's tags participate in the comparison. Only the resolved
    // source loses its tags, and single player reverses the operand order.
    let number = source & 0x3fff;
    if single {
        (target, number)
    } else {
        (number, target)
    }
}

pub fn wait_flags(flags: u32, waiting: bool) -> u32 {
    const WAIT: u32 = 0xa5;
    if waiting { flags | WAIT } else { flags & !WAIT }
}

pub fn delay(show_effects: bool) -> u16 {
    if show_effects { 1200 } else { 150 }
}

/// Co-op adds half with signed truncation, then the loadout scales the
/// already rounded result. An unknown option still divides by 100.
pub fn initial_health(base: i16, cooperative: bool, option: u32) -> (i16, bool) {
    let base = i32::from(base);
    let start = if cooperative { base + base / 2 } else { base };
    (scale(start, option) as i16, option == loadout::PROTECTED)
}

fn scale(start: i32, option: u32) -> i32 {
    let hundredths = match option {
        loadout::HARD => start.wrapping_mul(100),
        loadout::NORMAL => start.wrapping_mul(125),
        loadout::EASY => start.wrapping_mul(150),
        loadout::PROTECTED => 3_276_700,
        _ => start,
    };
    (hundredths / 100).min(i32::from(i16::MAX))
}

#[cfg(test)]
mod tests {
    #[test]
    fn every_initial_health_word_uses_the_rounded_coop_bonus_before_scaling() {
        for base in i16::MIN..=i16::MAX {
            let amount = i32::from(base);
            let half = amount.signum() * (amount.abs() >> 1);
            for coop in [false, true] {
                let start = amount + i32::from(coop) * half;
                let scales = [start, 5 * start / 4, 3 * start / 2, 32767, start / 100];
                for (i, expected) in scales.into_iter().enumerate() {
                    let actual = initial_health(base, coop, i as u32);
                    assert_eq!(actual, (expected.min(32767) as i16, i == 3));
                }
            }
        }
        assert_eq!(initial_health(101, true, 1), (188, false));
        assert_eq!(scale(i32::MIN, 1), -21474836);
    }

    use super::*;

    #[test]
    fn exact_expiry_and_overshoot_spend_the_tick() {
        assert_eq!(
            countdown(2, 2),
            Countdown {
                remaining: 0,
                spent: true
            }
        );
        let step = countdown(2, 7);
        assert_eq!(
            step,
            Countdown {
                remaining: 0xfffb,
                spent: true
            }
        );
        for idle in [0, 0x8000, step.remaining] {
            assert_eq!(
                countdown(idle, 1),
                Countdown {
                    remaining: idle,
                    spent: false
                }
            );
        }
        assert_eq!(countdown(1, u32::MAX).remaining, 2);
    }

    #[test]
    fn every_signed_heading_and_timer_word() {
        for raw in 0..=u16::MAX {
            let signed = i64::from(raw as i16);
            assert_eq!(
                pose(raw as i16),
                (signed.unsigned_abs() as u16, raw >= 32768)
            );
            for elapsed in [
                0,
                1,
                7,
                150,
                1199,
                1200,
                1201,
                u32::from(raw),
                65535,
                65536,
                u32::MAX,
            ] {
                let step = countdown(raw, elapsed);
                assert_eq!(step.spent, signed > 0);
                let after = if signed > 0 {
                    signed - i64::from(elapsed)
                } else {
                    signed
                };
                assert_eq!(step.remaining, after as u16);
            }
        }
    }

    #[test]
    fn only_the_source_loses_its_tags() {
        for raw in 0..=u16::MAX {
            let number = raw % 16384;
            for target in [13, 0x400d, raw, number, raw | 0x8000] {
                assert_eq!(credit(raw, target, false), (number, target));
                assert_eq!(credit(raw, target, true), (target, number));
            }
        }
    }

    #[test]
    fn clearing_wait_preserves_flags_set_by_other_actors() {
        assert_eq!(
            wait_flags(wait_flags(0x80000000, true) | 0x100, false),
            0x80000100
        );
    }

    #[test]
    fn silent_losses_have_a_brief_delay() {
        assert_eq!(delay(false), 150);
        assert_eq!(delay(true), 1200);
    }
}
