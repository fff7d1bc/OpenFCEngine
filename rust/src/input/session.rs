//! The menu poll and the mission sample share one controller. Polling is
//! throttled, while the first published gameplay input must see a held
//! direction even if a menu just sampled the same device.
use super::{keyboard::BUTTONS, published::ESCAPE, window::MENU_ACTIVE};
use crate::{
    mission::{
        level::ROLE,
        phase::{BOARD, PHASE, PLAY, SPLIT},
    },
    observation::start::PROGRESS,
    profile::progress,
    records::Records,
};

const MENU_CARD: u32 = 0x499a7c;
const SAVE_MODE: u32 = PROGRESS + progress::MODE as u32;
const ASSAULT: u8 = 0;

pub use super::controller::Mode;

#[derive(Clone, Copy, Debug, Default)]
pub struct Visit {
    pub active: bool,
    pub live: bool,
    pub leaving: bool,
    pub published: bool,
    pub playback: bool,
    pub cursor: bool,
    pub direct: bool,
}

impl Visit {
    /// A negative role selects both one- and two-player local missions.
    /// The split flag and save count may still describe the previous map.
    fn local(self, r: Records<'_>) -> bool {
        !self.playback && self.active && !self.leaving && (r.u32(ROLE) as i32) < 0
    }

    pub(crate) fn results(self, r: Records<'_>) -> bool {
        self.live && self.local(r) && r.u32(PHASE) == BOARD && r.u8(SAVE_MODE) == ASSAULT
    }

    pub fn mode(self, r: Records<'_>, setup: impl FnOnce() -> bool) -> Mode {
        if self.playback {
            return Mode::Off;
        }
        // Start has been accepted. During the load the D-pad belongs to
        // the next map even when a previous map already ran updates.
        if self.direct && !self.active && r.u8(MENU_ACTIVE) != 0 && r.u32(MENU_CARD) != 0 {
            return Mode::Loading;
        }
        if self.direct && self.local(r) && !self.live {
            return if self.published {
                Mode::Play
            } else {
                Mode::Loading
            };
        }
        if self.cursor && setup() {
            return Mode::Setup;
        }
        if self.results(r) {
            return Mode::Results;
        }
        if self.cursor { Mode::Menu } else { Mode::Play }
    }
}

pub struct PollClock(u32);
impl PollClock {
    pub const fn new() -> Self {
        Self(0)
    }
    pub fn due(&mut self, now: u32) -> bool {
        if now.wrapping_sub(self.0) < 4 {
            return false;
        }
        self.0 = now;
        true
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Sample {
    First { poll: bool },
    Play,
    Results,
}

pub trait Session {
    fn actions(&self, sample: Sample) -> u32;
    /// Record the merged pair or replace it with a replay pair. Return
    /// whether a live camera can still request the comparison view.
    fn record(&self) -> bool;
    fn arm_camera(&self, enable: bool);
}

impl Visit {
    fn play_pad(self, host: &impl Session) -> u32 {
        if !self.direct {
            return 0; // The legacy pad has already supplied synthetic keys.
        }
        // The first publication can precede the visit's first world
        // update. Pause and tactical map samples stay in that visit.
        let request = if self.published {
            Sample::Play
        } else {
            Sample::First { poll: !self.live }
        };
        host.actions(request)
    }
}

/// A pending LAN command owns the primary bindings on either seat.
/// Release the keyboard before a first controller poll can post events.
#[cfg(any(test, not(feature = "module-tests")))]
pub(crate) fn local_word(
    r: Records<'_>,
    visit: Visit,
    host: &impl Session,
    primary: impl FnOnce() -> u32,
) -> u32 {
    if !visit.local(r) || r.u32(PHASE) != PLAY {
        return 0;
    }
    let keys = primary();
    keys | visit.play_pad(host)
}

/// Read only this machine's bindings. A live match may have to wait for
/// another pilot before either set of commands belongs to the world.
pub fn collect(r: Records<'_>, visit: Visit, host: &impl Session) {
    let owner = r.controlled_pilot();
    if (visit.direct || owner.is_some()) && visit.local(r) {
        let actions = if r.u32(PHASE) == PLAY {
            visit.play_pad(host)
        } else if visit.direct && visit.results(r) {
            host.actions(Sample::Results)
        } else {
            0
        };
        if let Some(slot) = owner {
            // Read after the device callback. Both the primary bindings
            // and the pad belong to this machine's pilot, even on the board.
            // A second local table must not drive the other pilot.
            let local = r.u32(BUTTONS) | actions;
            r.set_u32(BUTTONS + 4 * slot, local);
            r.set_u32(BUTTONS + 4 * (slot ^ 1), 0);
        } else if actions != 0 {
            r.set_u32(BUTTONS, r.u32(BUTTONS) | actions);
        }
    }
}

pub fn record(r: Records<'_>, host: &impl Session) {
    if host.record() {
        // Playback owns its own comparison tick. Only a live pause needs
        // side packets, including a pause requested by the second player.
        let mut buttons = r.u32(BUTTONS);
        if r.u8(SPLIT) != 0 {
            buttons |= r.u32(BUTTONS + 4);
        }
        host.arm_camera(r.u32(PHASE) == PLAY && buttons & ESCAPE != 0);
    }
}

#[cfg(test)]
fn publish(r: Records<'_>, visit: Visit, host: &impl Session) {
    collect(r, visit, host);
    record(r, host);
}

#[cfg(test)]
mod tests;
