//! Replay inspection advances retained pictures only. An expired deadline
//! still checks the pending SDL queue before asking for the next picture.
use super::scan::{Modifiers, Scan};
use crate::replay::pause::Step;

pub fn wait(now: u64, until: u64) -> i32 {
    if until == 0 {
        12
    } else {
        until.saturating_sub(now).min(12) as i32
    }
}

pub fn key(scan: Scan, modifiers: Modifiers, repeat: bool) -> Option<Step> {
    if repeat || modifiers.ctrl() || modifiers.alt() || modifiers.gui() {
        return None;
    }
    Some(match scan {
        Scan::RIGHT => Step::Forward,
        Scan::LEFT if modifiers.shift() => Step::Previous,
        Scan::LEFT => Step::Rewind,
        Scan::N => Step::Note,
        Scan::C => Step::Compare,
        Scan::F8 => Step::Mark,
        Scan::ESCAPE | Scan::RETURN | Scan::KEYPAD_ENTER | Scan::SPACE => Step::Back,
        _ => return None,
    })
}

pub fn report(step: Step) -> Option<u8> {
    Some(match step {
        Step::Forward => 1,
        Step::Note => 2,
        Step::Rewind => 3,
        Step::Mark => 5,
        Step::Previous => 6,
        Step::Compare => 7,
        Step::Back => 0,
        Step::Play | Step::Unavailable => return None,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn no_deadline_has_a_bounded_wait_and_a_due_deadline_polls() {
        assert_eq!(wait(900, 0), 12);
        assert_eq!(wait(30, 300), 12);
        assert_eq!(wait(30, 39), 9);
        assert_eq!(wait(39, 39), 0);
        assert_eq!(wait(u64::MAX, 1), 0);
    }
    #[test]
    fn only_a_fresh_unmodified_press_or_shift_can_step() {
        for (scan, step) in [
            (Scan::LEFT, Step::Rewind),
            (Scan::RIGHT, Step::Forward),
            (Scan::C, Step::Compare),
            (Scan::N, Step::Note),
            (Scan::F8, Step::Mark),
            (Scan::RETURN, Step::Back),
            (Scan::ESCAPE, Step::Back),
            (Scan::KEYPAD_ENTER, Step::Back),
            (Scan::SPACE, Step::Back),
        ] {
            assert_eq!(key(scan, Modifiers(0), false), Some(step));
            assert_eq!(key(scan, Modifiers(0), true), None);
            for flag in [0x40, 0x80, 0x100, 0x200, 0x400, 0x800] {
                assert_eq!(key(scan, Modifiers(flag), false), None);
            }
        }
        assert_eq!(key(Scan::LEFT, Modifiers(1), false), Some(Step::Previous));
        assert_eq!(key(Scan::RIGHT, Modifiers(2), false), Some(Step::Forward));
        assert_eq!(report(Step::Previous), Some(6));
        assert_eq!(report(Step::Play), None);
    }
}
