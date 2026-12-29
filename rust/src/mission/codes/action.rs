//! Replay readers can validate a command without a live mission or pilot.
#![forbid(unsafe_code)]

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub(super) enum Action {
    Boost(u32),
    Refill(u32),
    Points,
    ChangeTexture,
    Finish,
    Override,
    Jump,
    Restore,
    RaiseLimit,
}

pub(super) fn decode(mut digits: u32) -> Option<Action> {
    use Action::*;
    // Each shift sees the preceding bit update.
    for _ in 0..10 {
        digits <<= 1;
        digits ^= (digits >> 3) & 0x800;
        digits ^= (digits >> 5) & 0x40;
        digits ^= (digits >> 2) & 0x8000;
        digits ^= (digits >> 16) & 1;
    }
    Some(match digits {
        0x32d496d => Boost(0),
        0x4f464f => Boost(1),
        0x63a563 => Boost(2),
        0x1bd6efd => Refill(0),
        0x3449b84 => Refill(1),
        0x58e758 => Refill(2),
        0xf8f778 => Points,
        0x16499a4 => ChangeTexture,
        0x1adcfed => Finish,
        0x31f78df => Override,
        0xfedae5da => Jump,
        0x11081 => Restore,
        0xa9cf51c => RaiseLimit,
        _ => return None,
    })
}

pub(crate) fn recognized(digits: u32) -> bool {
    decode(digits).is_some()
}
