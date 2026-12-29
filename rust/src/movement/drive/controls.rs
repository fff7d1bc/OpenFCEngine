//! The player sees remapped action bits. A request has an independent
//! turn as well as a travel mode. A turn alone still requests a sound.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(super) struct Mode(pub u8);

impl Mode {
    pub const IDLE: Self = Self(0);
    pub const SLOW_FORWARD: Self = Self(1);
    pub const SLOW_BACK: Self = Self(2);
    pub const FORWARD: Self = Self(3);
    pub const BACK: Self = Self(4);
    pub const SLOW_LEFT: Self = Self(5);
    pub const SLOW_RIGHT: Self = Self(6);
    pub const LEFT: Self = Self(7);
    pub const RIGHT: Self = Self(8);
    pub const USE_JUMP: Self = Self(9);
    pub const PREPARE: Self = Self(10);
    pub const LAUNCH: Self = Self(11);
    pub const RISE: Self = Self(12);
    pub const RUN_LAUNCH: Self = Self(13);
    pub const RUN_RISE: Self = Self(14);
    pub const FAST_PREPARE: Self = Self(15);
    pub const FAST_LAUNCH: Self = Self(16);
    pub const FAST_RISE: Self = Self(17);
    pub const HARD_LANDING: Self = Self(18);
    pub const HOVER_JUMP: Self = Self(19);

    pub fn travel(self) -> bool {
        self.longitudinal() || self.lateral()
    }
    pub fn longitudinal(self) -> bool {
        matches!(
            self,
            Self::SLOW_FORWARD | Self::SLOW_BACK | Self::FORWARD | Self::BACK
        )
    }
    pub fn lateral(self) -> bool {
        matches!(
            self,
            Self::SLOW_LEFT | Self::SLOW_RIGHT | Self::LEFT | Self::RIGHT
        )
    }
}

use crate::input::Actions;

#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) enum Turn {
    Neither,
    Left,
    Right,
}

#[derive(Clone, Copy)]
pub(super) struct Request {
    pub mode: Mode,
    pub turn: Turn,
}

impl Request {
    pub fn still(self) -> bool {
        self.mode == Mode::IDLE && self.turn == Turn::Neither
    }
    pub fn sound(self) -> u32 {
        if self.still() {
            40
        } else if self.mode == Mode::HOVER_JUMP && self.turn == Turn::Neither {
            42
        } else {
            41
        }
    }
}

impl Actions {
    const VIEW: u32 = Self::MAP | Self::CAMERA;

    pub fn local(self, map_open: bool) -> Self {
        if map_open { Self(0) } else { self }
    }
    pub fn toggle(self) -> bool {
        self.using() && self.0 & Self::TARGET != 0
    }
    pub fn map(self) -> bool {
        self.0 & Self::MAP != 0
    }
    pub fn view_only(self) -> Self {
        Self(self.0 & Self::VIEW)
    }
    pub fn during_change(self) -> Self {
        Self(self.0 & (Self::VIEW | Self::HEAVY | Self::SPECIAL | Self::GUN))
    }
    pub fn cancel_opposed(self) -> Self {
        let both = Self::LEFT | Self::RIGHT;
        if self.0 & both == both {
            Self(self.0 & !both)
        } else {
            self
        }
    }

    pub fn using(self) -> bool {
        self.0 & Self::USE != 0
    }
    pub fn jump(self) -> bool {
        self.0 & Self::JUMP != 0
    }

    pub(super) fn strafe(self) -> Turn {
        if self.0 & Self::RIGHT != 0 {
            Turn::Right
        } else if self.0 & Self::LEFT != 0 {
            Turn::Left
        } else {
            Turn::Neither
        }
    }

    pub(super) fn request(self, hover: bool) -> Request {
        // Forward overrides reverse, and right overrides left. A jump
        // takes priority over travel only while hovering.
        let slow = self.using();
        let mode = if hover && self.jump() {
            Mode::HOVER_JUMP
        } else if self.0 & Self::FORWARD != 0 {
            if slow {
                Mode::SLOW_FORWARD
            } else {
                Mode::FORWARD
            }
        } else if self.0 & Self::BACKWARD != 0 {
            if slow { Mode::SLOW_BACK } else { Mode::BACK }
        } else if slow && self.jump() {
            Mode::USE_JUMP
        } else {
            match (self.strafe(), slow) {
                (Turn::Right, true) => Mode::SLOW_RIGHT,
                (Turn::Right, false) => Mode::RIGHT,
                (Turn::Left, true) => Mode::SLOW_LEFT,
                (Turn::Left, false) => Mode::LEFT,
                _ => Mode::IDLE,
            }
        };
        let turn = if self.0 & Self::TURN_RIGHT != 0 {
            Turn::Right
        } else if self.0 & Self::TURN_LEFT != 0 {
            Turn::Left
        } else {
            Turn::Neither
        };
        Request { mode, turn }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn all_combinations_of_actor_actions() {
        let turns = [Turn::Neither, Turn::Left, Turn::Right, Turn::Right];
        let lateral = [[0, 7, 8, 8], [0, 5, 6, 6]];
        let travel = [[0, 3, 4, 3], [0, 1, 2, 1]];
        for bits in 0..65536usize {
            let slow = bits >> 9 & 1;
            let jump = bits >> 11 & 1 != 0;
            let forward = bits >> 14;
            let turn = turns[bits >> 12 & 3];
            let mut walk = lateral[slow][bits >> 4 & 3];
            if slow != 0 && jump {
                walk = 9;
            }
            if forward != 0 {
                walk = travel[slow][forward];
            }
            let hover = if jump { 19 } else { walk };
            let actions = Actions((bits as u32) << 16);
            assert_eq!(actions.request(false).mode, Mode(walk));
            assert!(actions.request(false).turn == turn);
            let request = actions.request(true);
            assert_eq!(request.mode, Mode(hover));
            assert!(request.turn == turn);
            let event = match (turn, hover) {
                (Turn::Neither, 0) => 40,
                (Turn::Neither, 19) => 42,
                _ => 41,
            };
            assert_eq!(request.sound(), event);
        }
    }
}
