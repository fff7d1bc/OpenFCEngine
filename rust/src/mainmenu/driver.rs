//! A replay enters the same menu as a live player. Waiting for a presented
//! frame between pointer events prevents polling bursts from skipping a
//! press. Timed comparisons retain their original settling and retry gaps.
use super::Point;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
#[repr(u8)]
pub enum Target {
    Load = 1,
    Start,
    Quit,
}

#[derive(Default, Clone, Copy)]
#[repr(C)]
pub struct Progress {
    pub ms: u32,
    pub frame: u32,
    pub since_return: u32,
    pub loaded: u8,
    pub started: u8,
    pub finished: u8,
    pub continuing: u8,
    pub viewer: u8,
}

impl Progress {
    pub fn target(self) -> Option<Target> {
        if self.finished != 0 {
            return (self.viewer == 0 && self.since_return > 650).then_some(Target::Quit);
        }
        if self.started != 0 || self.continuing != 0 {
            return None;
        }
        if self.loaded != 0 {
            (self.viewer != 0 || self.ms >= 4300).then_some(Target::Start)
        } else {
            (self.viewer != 0 || self.ms >= 3500).then_some(Target::Load)
        }
    }
}

#[derive(PartialEq, Eq, Clone, Copy)]
enum Phase {
    Idle,
    Settle,
    Move,
    Press,
    Release,
}
#[derive(PartialEq, Eq, Debug, Clone, Copy)]
pub enum Pointer {
    Move(u8),
    Press,
    Release,
}

pub struct Driver {
    phase: Phase,
    at: u32,
    frame: u32,
    attempts: u8,
    target: Option<Target>,
    point: Point,
}

impl Driver {
    pub const fn new() -> Self {
        Self {
            phase: Phase::Idle,
            at: 0,
            frame: 0,
            attempts: 0,
            target: None,
            point: Point { x: 0, y: 0 },
        }
    }

    pub fn poll(
        &mut self,
        now: Progress,
        locate: impl FnOnce(Target) -> Option<Point>,
    ) -> Result<Option<(Pointer, Point)>, Target> {
        let target = now.target();
        let ready = target.and_then(locate);
        if target != self.target || ready.is_none() {
            if target != self.target {
                self.attempts = 0;
            }
            self.target = target;
            let held = self.phase == Phase::Press;
            self.phase = Phase::Idle;
            // Deliver the matching release at the original position, even
            // when the press opened a different panel immediately.
            if held {
                return Ok(Some((Pointer::Release, self.point)));
            }
        }
        let (Some(target), Some(position)) = (target, ready) else {
            return Ok(None);
        };
        let age = now.ms.wrapping_sub(self.at);
        let frames = now.frame.wrapping_sub(self.frame);
        let event = match self.phase {
            Phase::Idle => {
                self.phase = Phase::Settle;
                None
            }
            _ if frames == 0 => return Ok(None),
            Phase::Settle | Phase::Release => {
                let retry = self.phase == Phase::Release;
                if (retry || now.viewer == 0)
                    && (frames < 2 || age < if retry { 1250 } else { 100 })
                {
                    return Ok(None);
                }
                if self.attempts == 3 {
                    return Err(target);
                }
                self.attempts += 1;
                self.point = position;
                self.phase = Phase::Move;
                Some(Pointer::Move(self.attempts))
            }
            _ if now.viewer == 0 && age < 120 => return Ok(None),
            Phase::Move => {
                self.phase = Phase::Press;
                Some(Pointer::Press)
            }
            Phase::Press => {
                self.phase = Phase::Release;
                Some(Pointer::Release)
            }
        };
        self.at = now.ms;
        self.frame = now.frame;
        Ok(event.map(|e| (e, self.point)))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    const LOAD: Point = Point { x: 157, y: 77 };
    const START: Point = Point { x: 484, y: 304 };

    #[test]
    fn load_start_and_quit_require_acknowledgement() {
        let mut p = Progress {
            ms: 3499,
            ..Default::default()
        };
        assert_eq!(p.target(), None);
        p.ms = 3500;
        assert_eq!(p.target(), Some(Target::Load));
        p.loaded = 1;
        p.ms = 4299;
        assert_eq!(p.target(), None);
        p.ms = 4300;
        assert_eq!(p.target(), Some(Target::Start));
        p.continuing = 1;
        assert_eq!(p.target(), None);
        p.started = 1;
        p.continuing = 0;
        assert_eq!(p.target(), None);
        p.finished = 1;
        p.since_return = 650;
        assert_eq!(p.target(), None);
        p.since_return += 1;
        assert_eq!(p.target(), Some(Target::Quit));
        p.viewer = 1;
        assert_eq!(p.target(), None);
    }

    #[test]
    fn lost_focus_and_held_release_use_the_old_coordinate() {
        let mut d = Driver::new();
        let mut state = Progress::default();
        for (ms, frame, pos, want) in [
            (3500, 17, None, None),
            (7200, 36, Some(LOAD), None),
            (7400, 37, Some(LOAD), None),
            (7600, 38, Some(LOAD), Some((Pointer::Move(1), LOAD))),
            (9000, 38, Some(LOAD), None),
            (9010, 39, Some(START), Some((Pointer::Press, LOAD))),
            (9020, 40, Some(START), None),
            (9130, 41, Some(START), Some((Pointer::Release, LOAD))),
            (9990, 50, Some(START), None),
            (9991, 50, Some(START), None),
            (10100, 53, Some(START), Some((Pointer::Move(1), START))),
            (10220, 56, Some(START), Some((Pointer::Press, START))),
            (10221, 56, None, Some((Pointer::Release, START))),
            (15400, 99, None, None),
        ] {
            state.ms = ms;
            state.frame = frame;
            state.loaded = (ms >= 9991).into();
            state.started = (ms >= 10221).into();
            assert_eq!(d.poll(state, |_| pos), Ok(want), "{ms}");
        }
    }

    #[test]
    fn a_stalled_page_retries_only_three_times() {
        let mut d = Driver::new();
        let mut poll = |ms, frame, ready: bool| {
            d.poll(
                Progress {
                    ms,
                    frame,
                    since_return: 651,
                    finished: 1,
                    ..Default::default()
                },
                |_| ready.then_some(LOAD),
            )
        };
        assert_eq!(poll(16000, 110, true), Ok(None));
        assert_eq!(poll(16100, 112, true), Ok(Some((Pointer::Move(1), LOAD))));
        assert_eq!(poll(16220, 115, false), Ok(None));
        assert_eq!(poll(17000, 130, true), Ok(None));
        for n in 0..2 {
            let at = 17100 + n * 1500;
            let f = 133 + n * 40;
            assert_eq!(
                poll(at, f, true),
                Ok(Some((Pointer::Move(2 + n as u8), LOAD)))
            );
            assert_eq!(
                poll(at + 120, f + 3, true),
                Ok(Some((Pointer::Press, LOAD)))
            );
            assert_eq!(
                poll(at + 240, f + 6, true),
                Ok(Some((Pointer::Release, LOAD)))
            );
            assert_eq!(poll(at + 1489, f + 39, true), Ok(None));
        }
        assert_eq!(poll(20100, 213, true), Err(Target::Quit));
    }

    #[test]
    fn the_viewer_advances_on_displayed_frames_across_wrap() {
        let mut d = Driver::new();
        for (ms, frame, want) in [
            (0, u32::MAX - 1, None),
            (1, u32::MAX - 1, None),
            (2, u32::MAX, Some(Pointer::Move(1))),
            (3, 0, Some(Pointer::Press)),
            (4, 1, Some(Pointer::Release)),
            (5, 2, None),
        ] {
            let p = Progress {
                ms,
                frame,
                viewer: 1,
                ..Default::default()
            };
            assert_eq!(d.poll(p, |_| Some(LOAD)), Ok(want.map(|e| (e, LOAD))));
        }
    }
}
