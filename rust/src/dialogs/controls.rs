//! `KEY_ROWS` maps display order to keyboard binding slots. Controller
//! actions have their own numbering. Keyboard slot 4 fires the gun,
//! while controller action 4 strafes left.
use super::{Control, Controls};
use crate::input::controller::layout::{OFF, TILT, stick_moves};

pub const KEY_ROWS: [(usize, &[u8]); 14] = [
    (0, b"MOVE FORWARD"),
    (1, b"MOVE BACKWARD"),
    (3, b"TURN LEFT"),
    (2, b"TURN RIGHT"),
    (10, b"STRAFE LEFT"),
    (11, b"STRAFE RIGHT"),
    (7, b"JUMP"),
    (4, b"FIRE GUN"),
    (12, b"FIRE HEAVY"),
    (6, b"FIRE SPECIAL"),
    (5, b"ACTION"),
    (13, b"CHANGE TARGET"),
    (9, b"CAMERA"),
    (8, b"MAP"),
];

pub fn action_name(action: u8) -> &'static [u8] {
    match action {
        0 => b"ACTION",
        1 => b"JUMP",
        2 => b"FIRE HEAVY",
        3 => b"MAP",
        4 => b"STRAFE LEFT",
        5 => b"STRAFE RIGHT",
        6 => b"FIRE SPECIAL",
        7 => b"FIRE GUN",
        8 => b"CAMERA",
        9 => b"CHANGE TARGET",
        _ => b"UNUSED",
    }
}

pub fn stick_name(role: u8) -> &'static [u8] {
    match role {
        0 => b"MOVE / TURN",
        1 => b"MOVE / STRAFE",
        2 => b"TURN ONLY",
        3 => b"STRAFE ONLY",
        OFF => b"OFF",
        _ => b"",
    }
}
pub fn in_use(role: u8, axes: i32) -> bool {
    role != OFF && (axes & 1 != 0 || stick_moves(role) && axes & 2 != 0)
}

pub fn stick_help(v: &Controls<'_>, focus: i32) -> &'static [u8] {
    if focus == 2 {
        return b"THE D-PAD ALWAYS MOVES AND TURNS.";
    }
    if focus == 1 && v.bindings[TILT] != u8::MAX {
        return b"OLDER BINDING   BOTH DIRECTIONS TRIGGER THE SAME BUTTON.";
    }
    match if focus == 0 { v.left } else { v.right } {
        0 => b"CLASSIC   UP / DOWN TO MOVE. LEFT / RIGHT TO TURN.",
        1 => b"UP / DOWN TO MOVE. LEFT / RIGHT TO STRAFE.",
        2 => b"LEFT / RIGHT TO TURN. UP / DOWN IGNORED.",
        3 => b"LEFT / RIGHT TO STRAFE. UP / DOWN IGNORED.",
        _ => b"NO MOVEMENT IN PLAY. STICK CLICKS STILL WORK.",
    }
}

pub fn footer(v: &Controls<'_>) -> &'static [u8] {
    match v.page {
        Control::Test if v.info.connected => b"START ON THIS PAD / ESC   BACK",
        Control::Test => b"ESC   BACK",
        Control::Sticks => {
            b"UP / DOWN   SELECT     LEFT / RIGHT   CHANGE     ENTER / A   NEXT     ESC / B   BACK"
        }
        Control::Remap if v.listening => {
            b"TILT DIRECTIONS ARE IN STICK MOVEMENT.    START / ESC   CANCEL"
        }
        Control::Remap => {
            b"ARROWS / D-PAD   MOVE    ENTER / A   SELECT    DEL / Y   UNMAP    ESC / B   BACK"
        }
        Control::Keyboard => b"ENTER / A   OK       ESC / B   BACK",
        Control::Home if v.follow_auto && v.info.count > 1 => {
            b"AUTO   USE THE D-PAD ON YOUR CONTROLLER    ENTER / A   SELECT    ESC / B   BACK"
        }
        Control::Home => {
            b"ARROWS / D-PAD    ENTER / A   SELECT    ESC / B   BACK    START   LAUNCH FROM SETUP"
        }
        _ => b"ARROWS / D-PAD    ENTER / A   SELECT    ESC / B   BACK",
    }
}
