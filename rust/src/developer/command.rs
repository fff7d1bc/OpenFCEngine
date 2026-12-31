//! IDs are part of recorded command streams. Append new actions.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
#[repr(u32)]
pub enum Command {
    Protect = 1,
    Heal,
    Ammo,
    Unlimited,
    Points,
    EnemyPoints,
    Friendly,
    Enemy,
    Clear,
    Boost,
    OpeningPoints,
    OpeningEnemyPoints,
}

impl Command {
    pub fn from_id(id: u32) -> Option<Self> {
        use Command::*;
        const ALL: [Command; 12] = [
            Protect,
            Heal,
            Ammo,
            Unlimited,
            Points,
            EnemyPoints,
            Friendly,
            Enemy,
            Clear,
            Boost,
            OpeningPoints,
            OpeningEnemyPoints,
        ];
        ALL.get(id.wrapping_sub(1) as usize).copied()
    }
}
