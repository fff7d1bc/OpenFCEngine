//! The saved preference and this mission's answer have different lifetimes.
//! A playback can write a comparison file. It must never ask the player to
//! record or enroll that file in the user's retention policy.
#![forbid(unsafe_code)]

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Choice {
    Off,
    Always,
    Ask { accepted: bool },
}

impl Choice {
    pub fn from_settings(setting: i32, playback: bool) -> Self {
        match (playback, setting) {
            (false, 1) => Self::Always,
            (false, 2) => Self::Ask { accepted: false },
            _ => Self::Off,
        }
    }

    pub fn setting(self) -> i32 {
        match self {
            Self::Off => 0,
            Self::Always => 1,
            Self::Ask { .. } => 2,
        }
    }

    pub fn enabled(self) -> bool {
        matches!(self, Self::Always | Self::Ask { accepted: true })
    }

    pub fn answer(&mut self, yes: bool) -> bool {
        if let Self::Ask { accepted } = self {
            *accepted = yes;
            return true;
        }
        false
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn only_a_prompt_accepts_an_answer() {
        for setting in [0, 1, 2, -1, i32::MAX] {
            for playback in [false, true] {
                let mut policy = Choice::from_settings(setting, playback);
                let stored = if playback {
                    0
                } else {
                    match setting {
                        1 | 2 => setting,
                        _ => 0,
                    }
                };
                assert_eq!(policy.setting(), stored);
                assert_eq!(policy.enabled(), stored == 1);
                for yes in [true, false, true] {
                    assert_eq!(policy.answer(yes), stored == 2);
                    assert_eq!(policy.enabled(), stored == 1 || stored == 2 && yes);
                    assert_eq!(policy.setting(), stored);
                }
                let reset = Choice::from_settings(policy.setting(), playback);
                assert_eq!(reset.enabled(), stored == 1);
            }
        }
    }
}
