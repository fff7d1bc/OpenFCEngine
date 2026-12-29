//! Translate action words for both standalone controllers and live pilots.

/// Published buttons have five different destinations on an actor.
pub mod published {
    pub const ESCAPE: u32 = 1 << 16;
    pub const USE: u32 = 1 << 22;
    pub const JUMP: u32 = 1 << 24;
    pub const SPECIAL: u32 = 1 << 25;
    pub const HEAVY: u32 = 1 << 26;
    pub const GUN: u32 = 1 << 27;
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct Actions(pub u32);

impl Actions {
    pub const CAMERA: u32 = 0x0004_0000;
    pub const MAP: u32 = 0x0008_0000;
    pub const LEFT: u32 = 0x0010_0000;
    pub const RIGHT: u32 = 0x0020_0000;
    pub const HEAVY: u32 = 0x0040_0000;
    pub const TARGET: u32 = 0x0080_0000;
    pub const SPECIAL: u32 = 0x0100_0000;
    pub const GUN: u32 = 0x0400_0000;
    pub const USE: u32 = 1 << 25;
    pub const JUMP: u32 = 1 << 27;
    pub const TURN_LEFT: u32 = 1 << 28;
    pub const TURN_RIGHT: u32 = 1 << 29;
    pub const FORWARD: u32 = 1 << 30;
    pub const BACKWARD: u32 = 1 << 31;

    pub fn from_published(word: u32) -> Self {
        const SHARED: u32 = published::ESCAPE
            | Actions::CAMERA
            | Actions::MAP
            | Actions::LEFT
            | Actions::RIGHT
            | Actions::TARGET
            | Actions::TURN_LEFT
            | Actions::TURN_RIGHT
            | Actions::FORWARD
            | Actions::BACKWARD;
        const REMAP: [(u32, u32); 5] = [
            (published::USE, Actions::USE),
            (published::JUMP, Actions::JUMP),
            (published::SPECIAL, Actions::SPECIAL),
            (published::HEAVY, Actions::HEAVY),
            (published::GUN, Actions::GUN),
        ];
        let mut actions = word & SHARED;
        for (button, action) in REMAP {
            if word & button != 0 {
                actions |= action;
            }
        }
        Self(actions)
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_actor_actions(published: u32) -> u32 {
    Actions::from_published(published).0
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn published_buttons_move_once_and_unassigned_bits_never_leak() {
        let map = [
            16, 0, 18, 19, 20, 21, 25, 23, 27, 24, 22, 26, 28, 29, 30, 31,
        ];
        for (i, dest) in map.into_iter().enumerate() {
            let input = (1 << (i + 16)) | u16::MAX as u32;
            assert_eq!(
                Actions::from_published(input).0,
                if dest == 0 { 0 } else { 1 << dest }
            );
        }
        assert_eq!(Actions::from_published(u32::MAX).0, 0xfffd_0000);
    }
}
