//! A close belongs either to the viewer window or to a recorded update.
//! Validate the latter only after both players' inputs have been published.
//! A tactical map can consume several inputs without a world update.
#![forbid(unsafe_code)]
use super::Recording;
use crate::mission::phase::{BOARD, PAUSE, PLAY};

#[derive(Default, Debug, Clone, Copy)]
#[repr(C)]
pub struct Boundary {
    pub tick: u32,
    pub phase: u32,
    pub last_dialog: u32,
    pub active: u8,
    pub live: u8,
    pub leaving: u8,
    pub publishing: u8,
}

impl Boundary {
    fn stable(self) -> bool {
        self.tick != 0
            && self.active != 0
            && self.live != 0
            && self.leaving == 0
            && self.publishing == 0
    }

    pub fn recording(self) -> Close {
        // Resume can have been written on this very same input.
        Close {
            paused: self.phase == PAUSE && self.last_dialog != self.tick,
            complete: self.stable() && matches!(self.phase, PLAY | BOARD | PAUSE),
        }
    }
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct Close {
    pub paused: bool,
    pub complete: bool,
}

#[derive(Default, Debug, Clone, Copy)]
#[repr(C)]
pub struct Playback {
    pub boundary: Boundary,
    pub consumed: u32,
    pub observed: u32,
    pub started: u8,
    pub running: u8,
    pub finished: u8,
    pub following: u8,
    pub posted: u8,
}

#[derive(Debug, PartialEq, Eq)]
pub enum Post {
    Wait,
    Invalid,
    Ready,
}
#[derive(Debug, PartialEq, Eq)]
pub enum Finish {
    Stopped,
    Incomplete,
    WrongBoundary,
    ExpectFooter,
    Posted,
}

impl Playback {
    pub fn check(self, source: &Recording, in_pause: bool) -> Post {
        let b = self.boundary;
        if source.close_tick == 0
            || source.close_tick != b.tick
            || self.posted != 0
            || (source.close_in_pause != 0) != in_pause
            || self.finished != 0
            || (!in_pause && b.phase == PAUSE)
        {
            // The recorded Resume must be read before a non-modal close.
            return Post::Wait;
        }
        let phase_ok = if in_pause {
            b.phase == PAUSE
        } else {
            matches!(b.phase, PLAY | BOARD)
        };
        if !phase_ok
            || !b.stable()
            || self.started == 0
            || self.running == 0
            || self.following != 0
            || self.consumed != b.tick
            || self.observed != source.states
        {
            Post::Invalid
        } else {
            Post::Ready
        }
    }

    pub fn finish(
        self,
        source: &Recording,
        reason: &[u8],
        paused: bool,
        watching: bool,
        stopping: bool,
    ) -> Finish {
        if watching {
            if stopping || (self.posted == 0 && matches!(reason, b"window-close" | b"exit")) {
                return Finish::Stopped;
            }
            if self.consumed != source.ticks || self.observed != source.states {
                return Finish::Incomplete;
            }
        }
        if source.close_tick == 0 {
            return Finish::ExpectFooter;
        }
        let saved = source
            .close_reason
            .split(|&v| v == 0)
            .next()
            .unwrap_or_default();
        if self.posted == 0
            || self.boundary.tick != source.close_tick
            || saved != reason
            || (source.close_in_pause != 0) != paused
        {
            return Finish::WrongBoundary;
        }
        Finish::Posted
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn only_a_published_input_can_end_a_recording() {
        let playing = Boundary {
            tick: 12,
            active: 1,
            live: 1,
            phase: PLAY,
            ..Boundary::default()
        };
        let paused = Boundary {
            phase: PAUSE,
            ..playing
        };
        let complete = Close {
            paused: false,
            complete: true,
        };
        assert_eq!(playing.recording(), complete);
        assert_eq!(
            Boundary {
                phase: BOARD,
                ..playing
            }
            .recording(),
            complete
        );
        assert_eq!(
            paused.recording(),
            Close {
                paused: true,
                ..complete
            }
        );
        assert_eq!(
            Boundary {
                last_dialog: 12,
                ..paused
            }
            .recording(),
            complete
        );
        for unstable in [
            Boundary { tick: 0, ..playing },
            Boundary {
                active: 0,
                ..playing
            },
            Boundary { live: 0, ..playing },
            Boundary {
                leaving: 1,
                ..playing
            },
            Boundary {
                publishing: 1,
                ..playing
            },
            Boundary {
                phase: crate::mission::phase::LOADING,
                ..playing
            },
        ] {
            assert!(!unstable.recording().complete);
        }
    }

    fn close() -> (Playback, Recording) {
        let mut source = Recording::empty();
        source.states = 5;
        source.ticks = 19;
        source.close_tick = 19;
        source.close_reason.copy_from_slice(b"window-close\0");
        (
            Playback {
                boundary: Boundary {
                    tick: 19,
                    phase: BOARD,
                    active: 1,
                    live: 1,
                    ..Default::default()
                },
                consumed: 19,
                observed: 5,
                started: 1,
                running: 1,
                ..Default::default()
            },
            source,
        )
    }

    #[test]
    fn closing_a_board_checks_two_independent_counters() {
        let (p, r) = close();
        assert_eq!(p.check(&r, false), Post::Ready);
        for bad in [
            Playback { consumed: 18, ..p },
            Playback { observed: 4, ..p },
            Playback { following: 1, ..p },
            Playback {
                boundary: Boundary {
                    publishing: 1,
                    ..p.boundary
                },
                ..p
            },
        ] {
            assert_eq!(bad.check(&r, false), Post::Invalid);
        }
        assert_eq!(Playback { posted: 1, ..p }.check(&r, false), Post::Wait);
    }

    #[test]
    fn pause_owns_the_final_dialog_until_resume() {
        let (mut p, mut r) = close();
        p.boundary.phase = PAUSE;
        assert_eq!(p.check(&r, false), Post::Wait);
        assert!(p.boundary.recording().paused);
        p.boundary.last_dialog = p.boundary.tick;
        assert!(!p.boundary.recording().paused);
        r.close_in_pause = 1;
        assert_eq!(p.check(&r, true), Post::Ready);
        p.boundary.phase = PLAY;
        assert_eq!(p.check(&r, true), Post::Invalid);
    }

    #[test]
    fn viewer_stop_does_not_confirm_a_recorded_close() {
        let (mut p, mut r) = close();
        let reason = b"window-close";
        assert_eq!(p.finish(&r, reason, false, true, false), Finish::Stopped);
        assert_eq!(
            p.finish(&r, reason, false, false, false),
            Finish::WrongBoundary
        );
        p.posted = 1;
        assert_eq!(p.finish(&r, reason, false, true, false), Finish::Posted);
        assert_eq!(
            p.finish(&r, b"exit", false, true, false),
            Finish::WrongBoundary
        );
        assert_eq!(
            p.finish(&r, reason, true, true, false),
            Finish::WrongBoundary
        );
        p.observed -= 1;
        assert_eq!(p.finish(&r, reason, false, true, false), Finish::Incomplete);
        assert_eq!(p.finish(&r, reason, false, true, true), Finish::Stopped);
        r.close_tick = 0;
        assert_eq!(
            p.finish(&r, b"success", false, false, false),
            Finish::ExpectFooter
        );
    }
}
