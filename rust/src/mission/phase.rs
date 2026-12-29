//! Shared state at a visit boundary. Loading a descriptor, opening the
//! tactical map and resuming a replay can all change the current phase
//! during an update. Read it again after callbacks.
#![forbid(unsafe_code)]

// The visit stores its equipment and the two result words side by side.
// Scripts and shortcuts use the same fields as mission completion.
pub const LOADOUT: u32 = 40;
pub const RESULT_A: u32 = 64;
pub const RESULT_B: u32 = 68;
#[cfg(not(any(test, feature = "module-tests")))]
pub const LEVEL: u32 = 76;
pub const ASSAULT: u32 = 1;

pub const PHASE: u32 = 0x511fb8;
pub const COUNTDOWN: u32 = 0x511fc0;
pub const SPLIT: u32 = 0x511f54;

// The pause and freeze flags are independent of PHASE. The tactical
// map can suspend action while continuing to sample both controllers.
pub const PAUSED: u32 = 0x511f68;
pub const FROZEN: u32 = 0x4996d0;

// Values shared with mission scripts. Unknown values fall through the
// normal status rules and must remain representable.
pub const OPEN: u32 = 1;
pub const LOADING: u32 = 2;
pub const PLAY: u32 = 4;
pub const LEAVE: u32 = 5;
pub const RETRY: u32 = 6;
pub const SUCCESS: u32 = 7;
pub const PAUSE: u32 = 8;
pub const OUTRO: u32 = 10;
pub const RESULT: u32 = 11;
pub const ALT_RESULT: u32 = 12;
pub const BOARD: u32 = 13;
pub const RELOAD: u32 = 14;
