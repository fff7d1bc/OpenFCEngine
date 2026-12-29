//! Controller samples use SDL axis order and a bit for each SDL gamepad
//! button. Saved layouts have a separate, stable numbering. Keep the two
//! representations apart until a sample becomes a gameplay action.
use crate::profile::settings::Pad;
mod axes;
mod delivery;
pub(crate) mod layout;
pub(crate) mod monitor;
pub(crate) mod routing;
pub use delivery::{Keys, Output};

#[derive(Clone, Copy, Debug, Eq, PartialEq, Default)]
#[repr(u8)]
pub enum Mode {
    #[default]
    Off,
    Menu,
    Panel,
    Play,
    Results,
    Setup,
    Remap,
    Test,
    Loading,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq, Default)]
#[repr(u8)]
pub enum Gate {
    #[default]
    Wait,
    Movement,
    Armed,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq, Default)]
#[repr(u8)]
pub enum Confirm {
    #[default]
    Released,
    Click,
    Return,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq, Default)]
pub struct State {
    pub left: [i8; 2],
    pub right: [i8; 2],
    pub lt: bool,
    pub rt: bool,
    pub tilt: bool,
    pub navigate: bool,
    pub gate: Gate,
    pub confirm: Confirm,
}

#[derive(Clone, Copy, Debug)]
pub struct Frame {
    pub layout: Pad,
    pub direct: bool,
    pub mode: Mode,
    pub axes: [i16; 6],
    pub buttons: u32,
    pub report: u8,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Activity {
    pub gate: Gate,
    pub idle: bool,
    pub deliberate: bool,
}

pub(crate) mod button {
    pub const A: u32 = 1;
    pub const B: u32 = 1 << 1;
    pub const X: u32 = 1 << 2;
    pub const Y: u32 = 1 << 3;
    pub const BACK: u32 = 1 << 4;
    pub const GUIDE: u32 = 1 << 5;
    pub const START: u32 = 1 << 6;
    pub const L3: u32 = 1 << 7;
    pub const R3: u32 = 1 << 8;
    pub const LB: u32 = 1 << 9;
    pub const RB: u32 = 1 << 10;
    pub const UP: u32 = 1 << 11;
    pub const DOWN: u32 = 1 << 12;
    pub const LEFT: u32 = 1 << 13;
    pub const RIGHT: u32 = 1 << 14;
    pub const STANDARD: u32 = A | B | X | Y | BACK | GUIDE | START | L3 | R3 | LB | RB;
    pub const DPAD: u32 = UP | DOWN | LEFT | RIGHT;
}

impl Gate {
    /// A menu can appear for one poll during an automatic advance.
    /// Carry movement across it only from an already armed direct pad.
    fn transfer(self, direct: bool, from: Mode, to: Mode, begin: bool) -> Self {
        if direct
            && self != Self::Wait
            && (begin || matches!(to, Mode::Menu | Mode::Loading))
            && matches!(from, Mode::Setup | Mode::Menu | Mode::Play | Mode::Loading)
        {
            Self::Movement
        } else {
            Self::Wait
        }
    }
}

impl Frame {
    fn pressed(self, mask: u32) -> bool {
        self.buttons & mask != 0
    }
    /// The active controller holds a direction to a lower release point.
    /// A newly seen or reassigned device has no direction history.
    pub fn activity(self, state: State, from: Mode, begin: bool) -> Activity {
        let changed = from != self.mode || begin;
        let gate = if changed {
            state.gate.transfer(self.direct, from, self.mode, begin)
        } else {
            state.gate
        };
        let previous = if changed || gate == Gate::Wait {
            State::default()
        } else {
            state
        };
        Activity {
            gate,
            idle: self.neutral(previous),
            deliberate: self.deliberate(),
        }
    }
}

#[cfg(test)]
mod tests;
