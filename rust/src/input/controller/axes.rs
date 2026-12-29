//! Direction changes, trigger edges and selection of the active device
//! use different thresholds. Carry hysteresis only for the current pad.
use super::{
    Frame, Mode, State,
    button::*,
    layout::{OFF, stick_moves},
};

pub(super) const PRESS: i32 = 8192;
pub(super) const TILT: i32 = 16384;

pub(super) fn pressed(value: i32, held: bool, press: i32) -> bool {
    value >= press || (held && value > press * 3 / 4)
}

pub(super) fn direction(value: i32, held: i8, press: i32) -> i8 {
    if pressed(value, held > 0, press) {
        1
    } else if pressed(-value, held < 0, press) {
        -1
    } else {
        0
    }
}
pub(super) fn threshold(deadzone: u8) -> i32 {
    (32768 * i32::from(deadzone) + 99) / 100
}

fn busy(role: u8, axes: [i16; 2], held: [i8; 2], press: i32) -> bool {
    (role != OFF && direction(axes[0].into(), held[0], press) != 0)
        || (stick_moves(role) && direction(axes[1].into(), held[1], press) != 0)
}

impl Frame {
    fn threshold(self) -> i32 {
        if self.direct {
            threshold(self.layout.deadzone)
        } else {
            PRESS
        }
    }
    fn roles(self) -> [u8; 2] {
        // Menus always retain the left pointer and panel navigation.
        if self.direct && matches!(self.mode, Mode::Play | Mode::Loading) {
            [self.layout.left, self.layout.right]
        } else {
            [0, OFF]
        }
    }
    fn left(self) -> [i16; 2] {
        [self.axes[0], self.axes[1]]
    }
    fn right(self) -> [i16; 2] {
        [self.axes[2], self.axes[3]]
    }
    pub(super) fn actions_idle(self, held: State) -> bool {
        let [_, _, rx, _, lt, rt] = self.axes.map(i32::from);
        !pressed(rt, held.rt, PRESS)
            && !(self.direct && pressed(lt, held.lt, PRESS))
            && !(self.direct && self.layout.uses_tilt() && pressed(rx.abs(), held.tilt, TILT))
            && !self.pressed(!DPAD)
    }
    pub(super) fn neutral(self, held: State) -> bool {
        let [left, right] = self.roles();
        let press = self.threshold();
        !busy(left, self.left(), held.left, press)
            && !busy(right, self.right(), held.right, press)
            && !self.pressed(DPAD)
            && self.actions_idle(held)
    }

    /// A connected standby device takes over on deliberate input only.
    /// The remap list accepts navigation alone. Guide belongs to the
    /// overlay. In the tester Start can exit only on the displayed pad.
    pub(super) fn deliberate(self) -> bool {
        let [left, mut right] = self.roles();
        let movement = busy(left, self.left(), [0; 2], TILT);
        if self.mode == Mode::Remap {
            return !self.pressed(STANDARD) && (movement || self.pressed(DPAD));
        }
        let ignored = if self.mode == Mode::Test {
            GUIDE | START
        } else {
            GUIDE
        };
        if self.pressed((STANDARD | DPAD) & !ignored)
            || movement
            || i32::from(self.axes[5]) >= TILT
            || (self.direct && i32::from(self.axes[4]) >= TILT)
        {
            return true;
        }
        if self.mode == Mode::Test {
            right = 0;
        } else if self.direct && self.layout.uses_tilt() {
            right = 2;
        }
        busy(right, self.right(), [0; 2], TILT)
    }
}

impl State {
    pub(super) fn read_axes(&mut self, frame: Frame) {
        let press = frame.threshold();
        let [x, y, rx, ry, lt, rt] = frame.axes.map(i32::from);
        self.left = [
            direction(x, self.left[0], press),
            direction(y, self.left[1], press),
        ];
        self.rt = pressed(rt, self.rt, PRESS);
        if frame.direct && matches!(frame.mode, Mode::Play | Mode::Results) {
            self.right = [
                direction(rx, self.right[0], press),
                direction(ry, self.right[1], press),
            ];
            self.lt = pressed(lt, self.lt, PRESS);
            self.tilt = frame.layout.uses_tilt() && pressed(rx.abs(), self.tilt, TILT);
        }
    }
}
