//! Difficulty and weapon choices shared by saves and live missions.
#![forbid(unsafe_code)]

pub const HARD: u32 = 0;
pub const NORMAL: u32 = 1;
pub const EASY: u32 = 2;
/// Saves also accept a fourth value. It grants the damage override and
/// 9,999 rounds, but has no corresponding row in the stock menu.
pub const PROTECTED: u32 = 3;

/// The selectors skip IDs 4 and 17. Icons, captions and LAN choices
/// follow this order even when a row is currently unavailable.
pub const MENU_ROWS: [[u32; 5]; 3] = [[0, 2, 1, 3, 5], [16, 18, 19, 20, 21], [32, 34, 33, 35, 36]];
pub const REWARD_ROW: usize = 4;

pub fn defaults() -> [u8; 3] {
    MENU_ROWS.map(|group| group[0] as u8)
}
