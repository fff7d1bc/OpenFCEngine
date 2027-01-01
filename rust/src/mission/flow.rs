//! Session status belongs to the front end. Phase belongs to the running
//! mission and can change during an input, resource or presentation call.
#![forbid(unsafe_code)]
use crate::actors::SESSION_MODE as MODE;
use crate::actors::pilots::PROXY;
use crate::mission::phase::{ASSAULT, RESULT_A, RESULT_B};
use crate::{
    actors::{Actor, CAPTAIN, CLOCK, DELTA, PLAYER_COUNT, SESSION, fields::POSITION, pilots},
    camera::{self, View},
    contacts,
    geometry::Vec3,
    input::{Latch, published},
    mission::phase::{
        ALT_RESULT, BOARD, COUNTDOWN, FROZEN, LEAVE, OPEN, PHASE, PLAY, RELOAD, RESULT, RETRY,
        SUCCESS,
    },
    records::Records,
};

pub mod frame;
#[cfg(test)]
mod tests;

#[cfg(test)]
use super::phase::{OUTRO, PAUSE, PAUSED};

pub(crate) const EXIT_AGE: u32 = 0x499730;
pub(crate) const FLASH: u32 = 0x511f6c;
const MENU_KEYS: u32 = 0x4996e0;
use crate::mission::level::INPUT;
const STATUS: u32 = 16;

#[cfg(any(test, not(feature = "module-tests")))]
pub fn status(r: Records<'_>) -> Option<(u32, Status)> {
    let active = r.u32(SESSION);
    if active == 0 {
        return None;
    }
    let raw = r.u32(active + STATUS);
    let status = match raw {
        0 => Status::Success,
        1 => Status::Defeat,
        2 => Status::Retry,
        3 => Status::Leave,
        _ => Status::Other,
    };
    Some((raw, status))
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Status {
    Success = 0,
    Defeat = 1,
    Retry = 2,
    Leave = 3,
    Other = 4,
}

impl Status {
    pub fn publish(self, r: Records<'_>) {
        r.set_u32(r.u32(SESSION) + STATUS, self as u32);
    }
}

fn pause_button(slot: u32) -> Latch {
    Latch::new(8 * slot, published::ESCAPE)
}

pub fn reset(r: Records<'_>) {
    r.set_u32(PLAYER_COUNT, 0);
    r.set_u32(CAPTAIN, 0);
    for i in 0..2 {
        r.set_u16(EXIT_AGE + 2 * i, 0);
        r.set_u16(FLASH + 2 * i, 0);
        pause_button(i).bind(r, MENU_KEYS);
    }
    r.set_u32(PHASE, OPEN);
    Status::Other.publish(r);
}

/// The progress multiply wraps before the signed divide. Clip negative
/// readings to an empty bar and overshoots to the right edge.
pub fn pixels(reported: u32) -> u32 {
    (reported.wrapping_mul(200) as i32 / 1024).clamp(0, 200) as u32
}

pub fn result(r: Records<'_>, finish_outro: impl FnOnce() -> bool) -> Status {
    match r.u32(PHASE) {
        LEAVE => Status::Leave,
        RETRY | RELOAD => Status::Retry,
        SUCCESS if r.u32(COUNTDOWN) == 0 && !finish_outro() => Status::Leave,
        SUCCESS => Status::Success,
        RESULT | ALT_RESULT => {
            // The score board latches a loss on equality. Its later
            // session status is the opposite bit, even for solo play.
            let session = r.u32(SESSION);
            if r.u32(session + RESULT_A) == r.u32(session + RESULT_B) {
                Status::Success
            } else {
                Status::Defeat
            }
        }
        _ => Status::Other,
    }
}

pub fn wants_pause(r: Records<'_>) -> bool {
    use crate::actors::pilots::ACTIONS;
    let sample = |i: u32| {
        let block = r.u32(r.player_key(i) + pilots::BLOCK);
        pause_button(i).sample(r, MENU_KEYS, r.u32(block + ACTIONS));
    };
    sample(0);
    let count = r.u32(PLAYER_COUNT);
    if count as i32 > 1 {
        sample(1);
    }
    pause_button(0).pressed(r, MENU_KEYS) || (count != 1 && pause_button(1).pressed(r, MENU_KEYS))
}

/// A result selected in the menu takes precedence over both the old
/// phase and a quit.
pub fn resume(r: Records<'_>, previous: u32, quit: bool) -> bool {
    if r.u32(PHASE) == ALT_RESULT {
        return false;
    }
    let phase = if quit { LEAVE } else { previous };
    r.set_u32(PHASE, phase);
    !matches!(phase, LEAVE | ALT_RESULT) && r.u8(FROZEN) == 0
}

pub fn advance_countdown(r: Records<'_>, service: impl FnOnce(), mut sound: impl FnMut(Actor)) {
    if r.u8(FROZEN) != 0 || r.u32(PHASE) != PLAY {
        return;
    }
    service();
    let remaining = r.u32(COUNTDOWN);
    if remaining as i32 <= 0 {
        return;
    }
    let next = remaining.wrapping_sub(r.u32(DELTA));
    r.set_u32(COUNTDOWN, next);
    if next as i32 > 0 {
        return;
    }
    r.set_u32(COUNTDOWN, u32::MAX);
    if r.u32(r.u32(SESSION) + MODE) != ASSAULT {
        r.set_u32(PHASE, RESULT);
        return;
    }
    for slot in 0..2 {
        let Some(actor) = Actor::at(r.player_key(slot)) else {
            continue;
        };
        sound(actor);
        // Both the pilot and its proxy can be replaced during the cue.
        if let Some(pilot) = Actor::at(r.player_key(slot)) {
            pilot.set_flags(r, pilot.flags(r) | 128);
            if let Some(proxy) = Actor::at(r.u32(pilot.key() + PROXY)) {
                proxy.set_flags(r, proxy.flags(r) | 128);
            }
        }
    }
    r.set_u32(PHASE, BOARD);
}

/// The two listeners share a keyboard. Process each shortcut with that
/// pilot's camera still selected, before looking up the next pilot.
pub fn update_listeners(
    r: Records<'_>,
    mut listen: impl FnMut(u32, Vec3, u32),
    mut shortcut: impl FnMut(u32),
) -> u32 {
    for slot in 0..2 {
        let actor = r.player_key(slot);
        if actor == 0 {
            return slot;
        }
        let block = r.u32(actor + pilots::BLOCK);
        let view = View::select(r, r.u8(block + pilots::CAMERA_ID) as i8 as u32);
        // A guide replaces the listening position. Heading still comes
        // from the pilot's camera.
        let guide = r.u32(camera::GUIDE);
        let heading = view.yaw(r);
        let listener = if guide == 0 { actor } else { guide };
        listen(slot, contacts::vector(r, listener + POSITION), heading);
        shortcut(slot);
    }
    2
}

#[derive(Debug, PartialEq, Eq)]
pub enum Shortcut {
    Key(u32),
    Confirm(u32),
}

impl Shortcut {
    /// A replay owns both pilots even when it contains no shortcuts.
    pub fn sample(
        role: i32,
        paired: bool,
        replay: bool,
        poll: impl FnOnce() -> u32,
        recorded: impl FnOnce() -> Option<u32>,
    ) -> Option<Self> {
        if role >= 0 || paired {
            None
        } else if replay {
            recorded().map(Self::Confirm)
        } else {
            Some(Self::Key(poll()))
        }
    }
}

pub fn shortcut(
    r: Records<'_>,
    player: u32,
    command: Shortcut,
    apply: impl FnOnce(u32) -> bool,
    mut cue: impl FnMut(u32, u32),
) {
    let input = INPUT + 4 * player;
    let command = match command {
        Shortcut::Key(key) => key,
        Shortcut::Confirm(digits) => {
            r.set_u32(input, digits);
            5
        }
    };
    match command {
        1..=4 => r.set_u32(
            input,
            r.u32(input).wrapping_mul(4).wrapping_add(command - 1),
        ),
        5 if apply(r.u32(input)) => {
            for event in [9, 21] {
                cue(event, r.player_key(player));
            }
        }
        5 | 6 => r.set_u32(input, 0),
        _ => (),
    }
}
