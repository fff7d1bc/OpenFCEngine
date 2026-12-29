//! One application can open several missions. An archive change, retry
//! and trip back through setup are distinct boundaries. A mission becomes
//! live on its first world update, never on a draw or an input sample.
#![forbid(unsafe_code)]
use crate::{
    actors::{Actor, PLAYER_COUNT, SESSION},
    camera::preferences::Preferences,
    menu::VISIT_PLAYERS,
    mission::{flow::Status, phase},
    records::Records,
    replay::endpoint::Boundary,
};
use core::ffi::CStr;

/// A normal local visit shares its display and accepts both input tables.
/// A dedicated screen and the pilot using local controls are independent.
#[derive(Default)]
pub struct PilotSetup {
    pub focus: Option<u32>,
    pub owner: Option<u32>,
    pub cameras: Option<[crate::camera::Options; 2]>,
}

impl PilotSetup {
    pub fn apply(self, r: Records<'_>, preferences: &mut Preferences) {
        if select_pilots(r, self.focus, self.owner)
            && (r.focused().is_some() || r.controlled_pilot().is_some() || self.cameras.is_some())
        {
            preferences.start_match(self.cameras);
        }
    }
}

/// A menu launch checks the archive before publishing the chosen players.
/// A direct retry opens it after the game has reset its actor count to zero.
/// The previous split flag and the saved player count can both be stale.
fn select_pilots(r: Records<'_>, focus: Option<u32>, owner: Option<u32>) -> bool {
    let players = match r.u32(PLAYER_COUNT) {
        0 if r.u32(SESSION) != 0 => r.u32(r.u32(SESSION) + VISIT_PLAYERS),
        count => count,
    };
    if players != 2 || !crate::mission::level::local(r) {
        return false;
    }
    r.set_local(focus, owner);
    true
}

pub fn close_pilots(r: Records<'_>, preferences: &mut Preferences) -> bool {
    r.set_local(None, None);
    preferences.finish_visit()
}

/// Actor creation is authoritative. A solo recording still owns its
/// cameras. A live solo visit must always use the local profile.
pub fn loaded_pilots(
    r: Records<'_>,
    preferences: &mut Preferences,
    playback: bool,
) -> Option<Actor> {
    if r.u32(PLAYER_COUNT) == 2 {
        return None;
    }
    r.set_local(None, None);
    if playback || !preferences.temporary() {
        return None;
    }
    let old = preferences.pair();
    preferences.finish_visit();
    (0..2).find_map(|i| {
        let body = Actor::at(r.player_key(i))?;
        (old[i as usize] != preferences.get(i)).then_some(body)
    })
}

#[derive(Default, Debug, Clone, Copy)]
pub struct Visit {
    pub id: u32,
    pub archive: Option<&'static CStr>,
    pub first_update: Option<u32>,
    pub phase: u32,
    pub leaving: bool,
    pub published: bool,
    pub outcome: Option<&'static CStr>,
}

/// Only entering setup ends an unfinished launch. An archive can also
/// be opened again by the loader, or directly after a retry or transfer.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Setup {
    NoVisit,
    FailedLoad,
    Played,
}

/// A retry is a request from the mission, independent of the scoreboard
/// outcome. The other endings only supply a label for the recording.
#[derive(Clone, Copy, PartialEq, Eq)]
pub enum End {
    Retry,
    Finish(&'static CStr),
}

impl End {
    pub fn reason(self) -> &'static CStr {
        match self {
            Self::Retry => c"retry",
            Self::Finish(reason) => reason,
        }
    }
}

impl Visit {
    pub fn active(self) -> bool {
        self.archive.is_some()
    }
    pub fn live(self) -> bool {
        self.first_update.is_some()
    }

    pub fn at_setup(self) -> Setup {
        if !self.active() {
            Setup::NoVisit
        } else if self.live() {
            Setup::Played
        } else {
            Setup::FailedLoad
        }
    }

    pub fn open(&mut self, archive: &'static CStr) {
        *self = Self {
            id: self.id.wrapping_add(1),
            archive: Some(archive),
            ..Self::default()
        };
    }

    pub fn close(&mut self) {
        // Keep the last visit number and phase for logging and the
        // subsequent retry decision. The next open resets all other fields.
        self.archive = None;
    }

    pub fn update(&mut self, phase: u32, at: u32) -> bool {
        if !self.active() {
            return false;
        }
        self.phase = phase;
        if self.live() {
            return false;
        }
        self.first_update = Some(at);
        true
    }

    pub fn update_count(self, now: u32) -> u32 {
        self.first_update
            .map_or(0, |first| now.wrapping_sub(first).wrapping_add(1))
    }

    pub fn boundary(self, phase: u32) -> Boundary {
        Boundary {
            phase,
            active: self.active().into(),
            live: self.live().into(),
            leaving: self.leaving.into(),
            ..Boundary::default()
        }
    }

    /// The PA scoreboard still has both result words. Read once before a
    /// rematch or a common menu exit replaces the match result.
    pub fn scoreboard(&mut self, current: u32, first: u32, second: u32) {
        if self.active() && self.live() && current == phase::BOARD && self.outcome.is_none() {
            self.outcome = Some(if first != second {
                c"pa-win"
            } else {
                c"pa-loss"
            });
        }
    }

    pub fn result(&mut self, status: Status) -> &'static CStr {
        self.outcome.get_or_insert(match status {
            Status::Success => c"success",
            Status::Defeat => c"defeat",
            Status::Retry => c"retry",
            Status::Leave => c"leave",
            Status::Other => c"unclassified",
        })
    }

    pub fn menu_reason(self) -> Option<&'static CStr> {
        (self.active() && self.live()).then_some(if self.leaving {
            c"leave"
        } else {
            self.outcome.unwrap_or(c"frontend")
        })
    }
}

/// A close request may reach several modal loops. Only the first matching
/// request may convert the engine's cancel code to a normal process exit.
#[derive(Clone, Copy, Default, PartialEq, Eq)]
pub enum Window {
    #[default]
    Idle,
    Dispatched,
    Consumed,
}

impl Window {
    pub fn dispatch(&mut self, playback_posted: bool, probe: bool, close_requested: bool) {
        if *self == Self::Idle && (playback_posted || (!probe && close_requested)) {
            *self = Self::Dispatched;
        }
    }
    pub fn take(&mut self, requested: u32, timeout: bool) -> bool {
        if *self != Self::Dispatched {
            return false;
        }
        *self = Self::Consumed;
        !timeout && requested == u32::MAX
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{camera::Options, mission::level::ROLE, records::fixture};

    #[test]
    fn setup_and_retry_use_their_own_counts_and_clear_on_failure_and_close() {
        fixture(0x490000, 0x90000, |r| {
            let mut visit = Visit::default();
            let mut cameras = Preferences::NEW;
            let session = 0x491000;
            r.set_u32(ROLE, u32::MAX);
            r.set_u32(SESSION, session);
            r.set_u32(session + VISIT_PLAYERS, 1);
            r.set_u32(PLAYER_COUNT, 2);
            visit.open(c"Conft");
            PilotSetup {
                focus: Some(0),
                owner: Some(1),
                cameras: None,
            }
            .apply(r, &mut cameras);
            assert_eq!(loaded_pilots(r, &mut cameras, false), None);
            assert_eq!((r.focused(), r.controlled_pilot()), (Some(0), Some(1)));
            assert_eq!(visit.at_setup(), Setup::FailedLoad);
            assert!(close_pilots(r, &mut cameras));
            visit.close();
            assert_eq!((r.focused(), r.controlled_pilot()), (None, None));
            r.set_u32(PLAYER_COUNT, 0);
            r.set_u32(session + VISIT_PLAYERS, 2);
            visit.open(c"Conft");
            PilotSetup {
                focus: Some(1),
                ..PilotSetup::default()
            }
            .apply(r, &mut cameras);
            assert_eq!((r.focused(), r.controlled_pilot()), (Some(1), None));
            r.set_u32(PLAYER_COUNT, 2);
            visit.update(phase::PLAY, 1);
            assert_eq!(visit.at_setup(), Setup::Played);
            visit.result(Status::Retry);
            assert!(close_pilots(r, &mut cameras));
            visit.close();
            r.set_u32(PLAYER_COUNT, 1);
            r.set_u8(phase::SPLIT, 1);
            assert!(!select_pilots(r, Some(1), Some(0)));
            assert_eq!((r.focused(), r.controlled_pilot()), (None, None));
            r.set_u32(PLAYER_COUNT, 2);
            PilotSetup::default().apply(r, &mut cameras);
            assert!(!close_pilots(r, &mut cameras));
            r.set_u32(ROLE, 0);
            assert!(!select_pilots(r, Some(1), Some(1)));
            assert_eq!(r.u8(phase::SPLIT), 1);
            assert_eq!(r.u32(ROLE), 0);
        });
    }

    #[test]
    fn a_solo_map_uses_its_own_settings_even_after_a_paired_setup() {
        fixture(0x490000, 0x90000, |r| {
            let mut p = Preferences::NEW;
            let paired = [Options {
                start: 4,
                ..Options::ORIGINAL
            }; 2];
            r.set_u32(ROLE, u32::MAX);
            r.set_player(0, 0x491000);
            for playback in [true, false] {
                r.set_u32(PLAYER_COUNT, 2);
                if playback {
                    p.watch(paired);
                }
                PilotSetup {
                    focus: None,
                    owner: Some(1),
                    cameras: Some(paired),
                }
                .apply(r, &mut p);
                r.set_u32(PLAYER_COUNT, 1);
                let changed = loaded_pilots(r, &mut p, playback);
                assert_eq!(changed, (!playback).then(|| Actor::at(0x491000).unwrap()));
                assert_eq!((r.focused(), r.controlled_pilot()), (None, None));
                assert_eq!(
                    p.pair(),
                    if playback {
                        paired
                    } else {
                        [Options::ORIGINAL; 2]
                    }
                );
                assert_eq!(close_pilots(r, &mut p), playback);
            }
        });
    }
    #[test]
    fn setup_ends_a_failed_stock_launch_before_the_same_map_can_open_again() {
        let mut v = Visit::default();
        assert_eq!(v.at_setup(), Setup::NoVisit);
        v.open(c"M2c");
        assert_eq!(v.result(Status::Other), c"unclassified");
        assert_eq!(v.menu_reason(), None); // A redraw is not a return to setup.
        assert_eq!(v.at_setup(), Setup::FailedLoad);
        assert_eq!(v.update_count(4), 0);
        v.close();
        assert_eq!(v.at_setup(), Setup::NoVisit);
        assert_eq!(v.archive, None);

        v.open(c"M2c");
        assert_eq!(v.id, 2);
        assert_eq!(v.outcome, None);
        assert!(v.update(phase::PLAY, 5));
        assert_eq!(v.result(Status::Retry), c"retry");
        assert_eq!(v.at_setup(), Setup::Played);
        v.close();
        // A missing archive on a direct retry leaves the old update
        // count intact. It must not be closed as another failed visit.
        assert!(v.live());
        assert_eq!(v.at_setup(), Setup::NoVisit);
        v.open(c"M2c");
        assert_eq!(v.id, 3);
        assert!(v.update(phase::PLAY, 6));
        assert_eq!(v.result(Status::Leave), c"leave");
        assert_eq!(v.menu_reason(), Some(c"leave"));
    }

    #[test]
    fn only_a_first_world_step_makes_a_live_visit() {
        let mut v = Visit::default();
        assert!(!v.update(phase::PLAY, 4));
        v.open(c"M2c");
        assert_eq!(v.menu_reason(), None);
        assert!(v.update(phase::PLAY, 6));
        assert!(!v.update(phase::PAUSE, 7));
        assert_eq!(v.update_count(8), 3);
        assert_eq!(v.phase, phase::PAUSE);
        v.leaving = true;
        let close = v.boundary(phase::PAUSE);
        assert_eq!(
            (close.phase, close.active, close.live, close.leaving),
            (phase::PAUSE, 1, 1, 1)
        );
        v.published = true;
        assert_eq!(v.menu_reason(), Some(c"leave"));
        v.close();
        assert_eq!(v.menu_reason(), None);
        v.open(c"M2c");
        assert_eq!(v.id, 2);
        assert!(!v.live() && !v.leaving && !v.published);
        assert_eq!(v.update_count(8), 0);
    }
    #[test]
    fn rematch_never_overwrites_the_first_assault_verdict() {
        for (a, b, expect) in [
            (0, 1, c"pa-win"),
            (1, 0, c"pa-win"),
            (1, 1, c"pa-loss"),
            (0, 0, c"pa-loss"),
        ] {
            let mut v = Visit::default();
            v.open(c"Mp");
            v.scoreboard(phase::BOARD, 0, 1);
            v.update(phase::PLAY, 10);
            v.scoreboard(phase::PLAY, 0, 1);
            assert!(v.outcome.is_none());
            v.scoreboard(phase::BOARD, a, b);
            v.scoreboard(phase::BOARD, a, b ^ 1);
            assert_eq!(v.result(Status::Retry), expect);
            assert_eq!(v.menu_reason(), Some(expect));
            assert_eq!(End::Finish(expect).reason(), expect);
            assert_eq!(End::Retry.reason(), c"retry");
            v.close();
            v.open(c"Mp");
            assert_eq!(v.result(Status::Defeat), c"defeat");
        }
    }
    #[test]
    fn a_close_is_consumed_once_even_on_failure() {
        for (requested, expired, ok) in [
            (0, false, false),
            (42, false, false),
            (u32::MAX, true, false),
            (u32::MAX, false, true),
        ] {
            let mut c = Window::Idle;
            c.dispatch(false, false, false);
            c.dispatch(false, true, true);
            assert!(!c.take(u32::MAX, false));
            c.dispatch(false, false, true);
            assert_eq!(c.take(requested, expired), ok);
            c.dispatch(true, true, true);
            assert!(!c.take(u32::MAX, false));
        }
        let mut c = Window::Idle;
        c.dispatch(true, true, false);
        assert!(c.take(u32::MAX, false));
    }
}
