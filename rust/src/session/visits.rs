//! One application can open several missions. An archive change, retry
//! and trip back through setup are distinct boundaries. A mission becomes
//! live on its first world update, never on a draw or an input sample.
#![forbid(unsafe_code)]
use crate::{
    mission::{flow::Status, phase},
    replay::endpoint::Boundary,
};
use core::ffi::CStr;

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

impl Visit {
    pub fn active(self) -> bool {
        self.archive.is_some()
    }
    pub fn live(self) -> bool {
        self.first_update.is_some()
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
