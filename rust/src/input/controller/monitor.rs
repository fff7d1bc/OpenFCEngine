//! Test Gamepad reports motion even on a disabled axis. Assignments,
//! trigger hysteresis and click bindings have the same ordering as play.
use super::{
    axes::{PRESS, TILT, direction, pressed, threshold},
    button::*,
    layout,
    routing::{Change, Sample},
};
use core::ffi::CStr;

const BUTTONS: [&[u8]; 26] = [
    b"A",
    b"B",
    b"X",
    b"Y",
    b"BACK",
    b"GUIDE",
    b"START",
    b"L3",
    b"R3",
    b"LB",
    b"RB",
    b"D-PAD UP",
    b"D-PAD DOWN",
    b"D-PAD LEFT",
    b"D-PAD RIGHT",
    b"MISC",
    b"PADDLE 1",
    b"PADDLE 2",
    b"PADDLE 3",
    b"PADDLE 4",
    b"TOUCHPAD",
    b"MISC 2",
    b"MISC 3",
    b"MISC 4",
    b"MISC 5",
    b"MISC 6",
];
const AXES: [[&[u8]; 2]; 6] = [
    [b"STICK LEFT", b"STICK RIGHT"],
    [b"STICK UP", b"STICK DOWN"],
    [b"RIGHT STICK LEFT", b"RIGHT STICK RIGHT"],
    [b"RIGHT STICK UP", b"RIGHT STICK DOWN"],
    [b"", b"LT"],
    [b"", b"RT"],
];

/// The panel font accepts a small uppercase alphabet. A device name
/// cannot supply icons, control codes or multiple lines.
pub(crate) fn display_name(bytes: &[u8]) -> [u8; 32] {
    let mut name = [0; 32];
    let mut n = 0;
    for &byte in bytes {
        if n == name.len() - 1 {
            break;
        }
        let c = byte.to_ascii_uppercase();
        if c.is_ascii_alphanumeric() || matches!(c, b'-' | b'.' | b'/') {
            name[n] = c;
        } else if n > 0 && name[n - 1] != b' ' {
            name[n] = b' ';
        } else {
            continue;
        }
        n += 1;
    }
    if n == 0 {
        name[..7].copy_from_slice(b"GAMEPAD")
    } else if name[n - 1] == b' ' {
        name[n - 1] = 0
    }
    name
}

#[repr(C)]
#[derive(Default)]
pub(crate) struct Meter {
    instance: u32,
    zone: i32,
    right_role: i32,
    axis: [i32; 6],
}

pub(crate) struct Info {
    pub instance: u32,
    pub ordinal: i32,
    pub count: i32,
    pub connected: bool,
    pub start_held: bool,
    pub held: u32,
    pub buttons: u32,
    pub horizontal: i32,
    pub vertical: i32,
    pub stick_active: i32,
    pub right_stick_active: i32,
    pub percent: [i32; 6],
    pub name: [u8; 32],
    pub input: [u8; 56],
}

impl Info {
    pub fn disconnected(count: i32) -> Self {
        let mut input = [0; 56];
        input[..12].copy_from_slice(b"DISCONNECTED");
        Self {
            instance: 0,
            ordinal: 0,
            count,
            connected: false,
            start_held: false,
            held: 0,
            buttons: 0,
            horizontal: 0,
            vertical: 0,
            stick_active: 0,
            right_stick_active: 0,
            percent: [0; 6],
            name: [0; 32],
            input,
        }
    }
    fn indicate(&mut self, label: &[u8]) {
        let n = self.input.iter().position(|&b| b == 0).unwrap();
        let start = if n == 0 { 0 } else { n + 2 };
        if !label.is_empty() && start + label.len() < self.input.len() {
            self.input[n..start].fill(b' ');
            self.input[start..start + label.len()].copy_from_slice(label);
        }
    }
    pub fn name(&self) -> &CStr {
        CStr::from_bytes_until_nul(&self.name).unwrap()
    }
    pub fn input(&self) -> &CStr {
        CStr::from_bytes_until_nul(&self.input).unwrap()
    }
    pub fn sample(&mut self, sample: Sample, zone: i32, right_role: i32, meter: &mut Meter) {
        let zone = if (10..=40).contains(&zone) { zone } else { 25 };
        if meter.instance != self.instance || meter.zone != zone || meter.right_role != right_role {
            *meter = Meter {
                instance: self.instance,
                zone,
                right_role,
                ..Meter::default()
            };
        }
        let tilt = right_role == i32::from(layout::OFF);
        self.input.fill(0);
        self.buttons = sample.buttons;
        for (i, label) in BUTTONS.into_iter().enumerate() {
            if sample.buttons & (1 << i) != 0 {
                self.indicate(label)
            }
        }
        for (i, value) in sample.axes.map(i32::from).into_iter().enumerate() {
            self.percent[i] = value * 100 / 32767;
            let press = match i {
                4 | 5 => PRESS,
                2 | 3 if tilt => TILT,
                _ => threshold(zone as u8),
            };
            let held = meter.axis[i];
            meter.axis[i] = if i == 2 && tilt {
                // Tilt is unsigned. Crossing the centre changes its label
                // without clearing a still-held press.
                if pressed(value.abs(), held != 0, press) {
                    value.signum()
                } else {
                    0
                }
            } else {
                i32::from(direction(value, held.signum() as i8, press))
            };
            if meter.axis[i] != 0 {
                self.indicate(AXES[i][usize::from(value > 0)])
            }
        }
        let [x, y, rx, ry, lt, rt] = meter.axis;
        self.held = layout::held_controls(sample.buttons, lt > 0, rt > 0, tilt && rx != 0);
        let mask = |x: i32, y: i32| i32::from(x != 0) | (i32::from(y != 0) << 1);
        self.stick_active = mask(x, y);
        self.right_stick_active = mask(rx, ry);
        let along = |positive, negative, value| {
            i32::from(sample.buttons & positive != 0 || value > 0)
                - i32::from(sample.buttons & negative != 0 || value < 0)
        };
        self.horizontal = along(RIGHT, LEFT, x);
        self.vertical = along(DOWN, UP, y);
        if self.input[0] == 0 {
            self.indicate(b"NEUTRAL")
        }
    }
}

#[repr(C)]
#[derive(Default)]
pub(crate) struct Capture {
    pub instance: u32,
    held: u32,
    start_held: i32,
}
impl Capture {
    pub fn begin(info: &Info) -> Self {
        Self {
            instance: info.instance,
            held: info.held & !(1 << layout::TILT),
            start_held: info.start_held.into(),
        }
    }
    /// A disconnected source, focus loss or a new mapping ends the
    /// assignment. Only fresh presses on the pinned device can bind.
    pub fn read(&mut self, change: Option<Change>) -> i32 {
        const CANCEL: i32 = -1;
        const WAIT: i32 = -2;
        if self.instance == 0 {
            return CANCEL;
        }
        let (control, down) = match change {
            Some(Change::Focus(_, false)) => return CANCEL,
            Some(Change::Remove(id) | Change::Remap(id)) if id == self.instance => return CANCEL,
            Some(Change::Button(id, button, down)) if id == self.instance => {
                if button == 6 {
                    let cancel = down && self.start_held == 0;
                    self.start_held = down.into();
                    return if cancel { CANCEL } else { WAIT };
                }
                let Some(control) = layout::control(button) else {
                    return WAIT;
                };
                (control, down)
            }
            Some(Change::Axis(id, axis @ (4 | 5), v)) if id == self.instance => {
                let control = usize::from(axis) + 2;
                (
                    control,
                    pressed(v.into(), self.held & (1 << control) != 0, PRESS),
                )
            }
            _ => return WAIT,
        };
        let bit = 1 << control;
        let fresh = down && self.held & bit == 0;
        if down {
            self.held |= bit
        } else {
            self.held &= !bit
        }
        if fresh { control as i32 } else { WAIT }
    }
}
