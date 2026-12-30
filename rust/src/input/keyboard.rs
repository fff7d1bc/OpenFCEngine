//! The sample follows the original key polling order, once per player.
//! Held keys use the low byte of a controls.txt binding. The shared
//! Escape pair is outside both live tables.
use super::{Actions, published};
use crate::records::Records;

pub const BUTTONS: u32 = 0x511f38;
pub(crate) const TABLE: u32 = 0x511c20;
const ESCAPE: u32 = 0x48afa0;
pub(crate) const ROW_BYTES: u32 = 8;
pub(crate) const ROWS: u32 = 16;
pub(crate) const MAP_SLOT: u32 = 8;
pub(crate) const CAMERA_SLOT: u32 = 9;
const POLLS: [(u32, u32); 14] = [
    (0, Actions::FORWARD),
    (1, Actions::BACKWARD),
    (2, Actions::TURN_RIGHT),
    (3, Actions::TURN_LEFT),
    (4, published::GUN),
    (12, published::HEAVY),
    (6, published::SPECIAL),
    (7, published::JUMP),
    (5, published::USE),
    (MAP_SLOT, Actions::MAP),
    (10, Actions::LEFT),
    (11, Actions::RIGHT),
    (13, Actions::TARGET),
    (CAMERA_SLOT, Actions::CAMERA),
];

pub(crate) fn word(r: Records<'_>, player: u32, mut down: impl FnMut(u8) -> bool) -> u32 {
    let start = TABLE + ROWS * ROW_BYTES * player;
    let bindings = POLLS
        .into_iter()
        .map(|(slot, action)| (start + ROW_BYTES * slot, action));
    let mut held = 0;
    for (pair, action) in bindings.chain([(ESCAPE, published::ESCAPE)]) {
        // Device zero denotes a keyboard or a pointer binding.
        if r.u32(pair) == 0 && down(r.u32(pair + 4) as u8) {
            held |= action;
        }
    }
    held
}

pub fn sample(r: Records<'_>, mut down: impl FnMut(u8) -> bool) {
    for player in 0..2 {
        r.set_u32(BUTTONS + 4 * player, word(r, player, &mut down));
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum Edge {
    Idle,
    Held,
    Released,
    Pressed,
}
impl Edge {
    // Only a held key goes through Released. A tap goes directly to Idle.
    fn next(self, down: bool) -> Self {
        match (self, down) {
            (Self::Idle, true) => Self::Pressed,
            (_, true) => Self::Held,
            (Self::Held, false) => Self::Released,
            (_, false) => Self::Idle,
        }
    }
}

pub struct Shortcuts([Edge; 6]);
impl Shortcuts {
    pub const fn new() -> Self {
        Self([Edge::Idle; 6])
    }
    pub fn poll(&mut self, mut down: impl FnMut(u8) -> bool) -> u32 {
        const F1: u8 = 0x70;
        const F10: u8 = 0x79;
        // Update edges even without F10. Later function keys win ties.
        let modified = down(F10);
        let mut selected = 0;
        for (index, edge) in self.0.iter_mut().enumerate() {
            *edge = edge.next(down(F1 + index as u8));
            if modified && *edge == Edge::Pressed {
                selected = 1 + index as u32;
            }
        }
        selected
    }
}

#[cfg(test)]
mod tests;
