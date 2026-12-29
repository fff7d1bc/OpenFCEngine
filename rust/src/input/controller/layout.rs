//! Profiles store one action byte per physical control. The original
//! unsigned right-stick tilt occupies slot 9, ahead of the stick clicks.
use super::{Frame, State, button::*};
use crate::{
    input::{Actions, published},
    profile::settings::Pad,
};

pub(crate) const TILT: usize = 9;
const MAP: u32 = Actions::MAP;
const CAMERA: u32 = Actions::CAMERA;
const ASSIGNMENTS: [u32; 10] = [
    published::USE,
    published::JUMP,
    published::HEAVY,
    MAP,
    Actions::LEFT,
    Actions::RIGHT,
    published::SPECIAL,
    published::GUN,
    CAMERA,
    Actions::TARGET,
];

impl Pad {
    pub fn buttons(self, held: u32) -> u32 {
        let mut actions = 0;
        for (index, assignment) in self.binding.into_iter().enumerate() {
            if held & (1 << index) != 0
                && let Some(mask) = ASSIGNMENTS.get(usize::from(assignment))
            {
                actions |= mask;
            }
        }
        actions
    }

    /// The scoreboard checks Map first. Back also leaves when the
    /// Camera assignment has been moved or cleared.
    pub fn board_action(self, held: u32) -> u32 {
        let bound = self.buttons(held);
        if bound & MAP != 0 {
            MAP
        } else if bound & CAMERA != 0 || held & (1 << 8) != 0 {
            CAMERA
        } else {
            0
        }
    }

    pub(super) fn uses_tilt(self) -> bool {
        self.binding[TILT] != u8::MAX
    }
    pub(crate) fn report_chord(self) -> bool {
        self.binding[10..] == [u8::MAX; 2]
    }
}

const PHYSICAL: [u32; 12] = [A, B, X, Y, LB, RB, 0, 0, BACK, 0, L3, R3];

pub(super) fn control(button: u8) -> Option<usize> {
    let mask = 1u32.checked_shl(button.into())?;
    PHYSICAL.iter().position(|&physical| physical == mask)
}

pub(super) fn held_controls(buttons: u32, lt: bool, rt: bool, tilt: bool) -> u32 {
    let mut held = (u32::from(lt) << 6) | (u32::from(rt) << 7) | (u32::from(tilt) << TILT);
    for (i, button) in PHYSICAL.into_iter().enumerate() {
        if buttons & button != 0 {
            held |= 1 << i;
        }
    }
    held
}

pub(super) fn directions(buttons: u32) -> u32 {
    let mut word = 0;
    for (physical, action) in [
        (LEFT, Actions::TURN_LEFT),
        (RIGHT, Actions::TURN_RIGHT),
        (UP, Actions::FORWARD),
        (DOWN, Actions::BACKWARD),
    ] {
        if buttons & physical != 0 {
            word |= action;
        }
    }
    word
}

pub(crate) fn stick_moves(role: u8) -> bool {
    matches!(role, 0 | 1)
}
pub(crate) const OFF: u8 = 4;
fn movement(role: u8, [x, y]: [i8; 2]) -> u32 {
    if role == OFF {
        return 0;
    }
    let mut bits = match (matches!(role, 1 | 3), x.signum()) {
        (true, -1) => Actions::LEFT,
        (true, 1) => Actions::RIGHT,
        (false, -1) => Actions::TURN_LEFT,
        (false, 1) => Actions::TURN_RIGHT,
        _ => 0,
    };
    if stick_moves(role) {
        bits |= match y.signum() {
            -1 => Actions::FORWARD,
            1 => Actions::BACKWARD,
            _ => 0,
        };
    }
    bits
}

/// Opposite digital directions cancel after mapping. A turn and a
/// strafe coexist, and both strafe buttons alone retain their old effect.
fn combine(movement: u32, buttons: u32) -> u32 {
    let mut word = movement | buttons;
    for pair in [
        Actions::TURN_LEFT | Actions::TURN_RIGHT,
        Actions::FORWARD | Actions::BACKWARD,
    ] {
        if word & pair == pair {
            word &= !pair;
        }
    }
    let strafe = Actions::LEFT | Actions::RIGHT;
    if movement & strafe != 0 && word & strafe == strafe {
        word &= !strafe;
    }
    word
}

impl State {
    pub(super) fn held(self, frame: Frame) -> u32 {
        held_controls(frame.buttons, self.lt, self.rt, self.tilt)
    }
    pub(super) fn play(self, frame: Frame, walk_only: bool) -> u32 {
        let motion = directions(frame.buttons)
            | movement(frame.layout.left, self.left)
            | movement(frame.layout.right, self.right);
        let buttons = if walk_only {
            0
        } else {
            frame.layout.buttons(self.held(frame))
        };
        combine(motion, buttons)
    }
}
