//! The viewer runs a real simulation. Fast travel skips presentation only.
//! A destination can be a clock position, a bookmark, or an exact comparison
//! of an earlier camera. They differ when an input produces no picture.
#![forbid(unsafe_code)]
use super::{Details, Point, review::History};
use core::ffi::CStr;

pub const SECOND: u64 = 300;
pub const RETAIN: u64 = 10 * SECOND;
const PREVIEW_MS: u64 = 125;

#[derive(Clone, Copy, Default, PartialEq, Eq, Debug)]
#[repr(u32)]
pub enum Speed {
    Quarter,
    Half,
    #[default]
    Normal,
    Double,
    Quadruple,
}

impl Speed {
    pub const ALL: [Self; 5] = [
        Self::Quarter,
        Self::Half,
        Self::Normal,
        Self::Double,
        Self::Quadruple,
    ];

    pub fn from_index(index: u32) -> Option<Self> {
        Self::ALL.get(index as usize).copied()
    }

    pub fn advance(self, backwards: bool) -> Self {
        let n = Self::ALL.len();
        let delta = if backwards { n - 1 } else { 1 };
        Self::ALL[(self as usize + delta) % n]
    }

    pub fn label(self) -> &'static CStr {
        match self {
            Self::Quarter => c"0.25X",
            Self::Half => c"0.5X",
            Self::Normal => c"NORMAL",
            Self::Double => c"2X",
            Self::Quadruple => c"4X",
        }
    }

    /// Keep fractions of a millisecond until the last possible moment.
    pub fn duration(self, units: u64) -> u64 {
        units
            * match self {
                Self::Quarter => 4000,
                Self::Half => 2000,
                Self::Normal => 1000,
                Self::Double => 500,
                Self::Quadruple => 250,
            }
    }
}

#[derive(Clone, Copy, Default, Debug)]
pub struct Pacing {
    deadline: Option<u64>,
}

impl Pacing {
    #[cfg(any(test, feature = "module-tests"))]
    pub fn from_deadline(deadline: u64) -> Self {
        Self {
            deadline: (deadline != 0).then_some(deadline),
        }
    }
    #[cfg(any(test, feature = "module-tests"))]
    pub fn deadline(&self) -> u64 {
        self.deadline.unwrap_or(0)
    }

    pub fn delay(&mut self, now_ms: u64, delta: u32, speed: Speed) -> u32 {
        let now = now_ms * SECOND;
        // A stall over 100ms moves the origin. Never catch up by skipping inputs.
        let next = match self.deadline {
            Some(d) if now <= d + 100 * SECOND => d + speed.duration(u64::from(delta)),
            _ => now,
        };
        // An unstarted desktop clock never establishes an origin. Keep
        // the zero sentinel even without the old controls round trip.
        self.deadline = (next != 0).then_some(next);
        (next.saturating_sub(now) / SECOND) as u32
    }
}

#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub enum AfterSeek {
    #[default]
    Pause,
    Inspect,
    Compare {
        inspect: bool,
    },
}

impl AfterSeek {
    pub fn inspect(self) -> bool {
        matches!(self, Self::Inspect | Self::Compare { inspect: true })
    }

    pub fn compare(self) -> bool {
        matches!(self, Self::Compare { .. })
    }
}

#[derive(Clone, Copy, Default, Debug)]
pub struct Destination {
    pub point: Point,
    pub bookmark: u32,
    pub after: AfterSeek,
    pub restarted: bool,
}

impl Destination {
    pub fn exact(self) -> bool {
        self.bookmark != 0 || self.after.compare()
    }

    pub fn in_progress(self) -> bool {
        self.point.tick != 0
    }

    pub fn outside_cache(self, at: Point) -> bool {
        at.tick < self.point.tick && self.point.elapsed.saturating_sub(at.elapsed) > RETAIN
    }

    pub fn wants_preview(self, at: Point, hd: bool) -> bool {
        // The original renderer always has a software frame at unlock.
        // HD needs both cameras drawn to keep a picture in the cache.
        at.tick < self.point.tick && (!hd || self.outside_cache(at))
    }

    pub fn start(details: &Details, row: u32) -> Option<Self> {
        if row == 0 {
            return Some(Self::default());
        }
        let mark = details.marks.get((row - 1) as usize)?;
        let tick = details.mark_tick(row);
        (tick != 0 && tick <= details.ticks).then_some(Self {
            point: Point {
                tick,
                elapsed: mark.elapsed,
            },
            bookmark: row,
            ..Self::default()
        })
    }

    pub fn compare_at(self, at: Point, latest: u32) -> bool {
        at == self.point && at.tick == latest
    }
}

/// A request shared between the browser and its fresh child process.
/// Keep integer discriminants on this boundary, validate before use.
#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Request {
    pub selected: u32,
    pub prior: u32,
    pub rate: u32,
    pub back: u32,
    pub from: u32,
    pub inspect: u32,
    pub back_time: u64,
}

impl Request {
    pub fn restart(&mut self, from: u32, destination: Destination, speed: Speed) {
        self.selected = destination.bookmark;
        self.rate = speed as u32;
        self.from = from;
        self.back = destination.point.tick;
        self.back_time = destination.point.elapsed;
        self.inspect =
            u32::from(destination.after.inspect()) | (u32::from(destination.after.compare()) << 1);
    }

    pub fn decode(self, details: &Details) -> Option<(Speed, Destination)> {
        let rate = Speed::from_index(self.rate)?;
        let mut dest = Destination::start(details, self.selected)?;
        if self.back == 0 {
            return (self.inspect == 0).then_some((rate, dest));
        }
        let after = match self.inspect {
            0 => AfterSeek::Pause,
            1 => AfterSeek::Inspect,
            2 | 3 => AfterSeek::Compare {
                inspect: self.inspect == 3,
            },
            _ => return None,
        };
        // A late pause can miss the second renderer. Only an explicit
        // comparison may restart on exactly the same input.
        if self.from > details.ticks
            || self.back > self.from
            || (self.back == self.from && !after.compare())
            || (self.selected != 0 && self.back != dest.point.tick)
        {
            return None;
        }
        dest.point = Point {
            tick: self.back,
            elapsed: self.back_time,
        };
        dest.restarted = true;
        dest.after = after;
        Some((rate, dest))
    }
}

#[derive(Clone, Copy, Default)]
pub struct Playback {
    pub head: Point,
    pub destination: Destination,
    pub speed: Speed,
    pub pause: bool,
    pub mark: bool,
    pub cancel: bool,
    pub omitted: bool,
    pub armed_tick: u32,
    pub next_preview: u64,
    pub pacing: Pacing,
}

impl Playback {
    pub fn request_pause(&mut self, escape: bool, bookmark: bool) {
        self.pause = true;
        self.mark |= bookmark;
        // Escape during a restart pauses travel, even before the first tick.
        self.cancel |= escape && self.head.tick == 0 && !self.destination.restarted;
    }

    pub fn pause_before(&self, tick: u32) -> bool {
        let dest = self.destination;
        dest.in_progress()
            && tick > 1
            && ((self.pause && !self.omitted) || (dest.exact() && tick > dest.point.tick))
    }

    pub fn step(&mut self, tick: u32, delta: u32, hd: bool, now_ms: u64) {
        self.head.tick = tick;
        self.head.elapsed += u64::from(delta);
        self.omitted = !self.pause
            && self.destination.wants_preview(self.head, hd)
            && now_ms < self.next_preview;
        self.armed_tick = if !self.omitted && (self.pause || tick == self.destination.point.tick) {
            tick
        } else {
            0
        };
    }

    pub fn picture(&mut self, tick: u32, hd: bool, now_ms: u64) -> Picture {
        if self.omitted {
            return Picture::Hidden;
        }
        if self.pause {
            return Picture::Pause;
        }
        if self
            .destination
            .wants_preview(Point { tick, ..self.head }, hd)
        {
            self.next_preview = now_ms + PREVIEW_MS;
            return Picture::Preview;
        }
        if super::review::picture_due(tick, self.destination.point.tick, self.destination.exact()) {
            Picture::Pause
        } else {
            Picture::Normal
        }
    }

    /// A final input with no picture may fall back to the last complete
    /// image once. Never redirect a bookmark, comparison, or retry.
    pub fn fallback(&self, history: &History) -> Option<Point> {
        let dest = self.destination;
        let last = history.last()?;
        (!dest.exact()
            && !dest.restarted
            && !dest.after.inspect()
            && last.tick < dest.point.tick
            && dest.point.tick <= self.head.tick)
            .then_some(last)
    }

    pub fn silent(&self) -> bool {
        self.destination.in_progress() || self.speed != Speed::Normal
    }
}

#[derive(Debug, PartialEq, Eq)]
pub enum Picture {
    Hidden,
    Normal,
    Preview,
    Pause,
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::replay::{MARKS, Mark, NOTE};

    fn details() -> Details {
        Details {
            ticks: 200,
            custom_bytes: 0,
            elapsed: 1600,
            count: 1,
            total: 1,
            marks: [Mark {
                tick: 42,
                elapsed: 336,
                text: [0; NOTE + 1],
            }; MARKS],
        }
    }

    #[test]
    fn only_a_comparison_can_request_the_same_input_again() {
        let d = details();
        let mut r = Request {
            selected: 1,
            rate: 2,
            ..Request::default()
        };
        let (speed, seek) = r.decode(&d).unwrap();
        assert_eq!(speed, Speed::Normal);
        assert!(seek.exact());
        assert_eq!(
            seek.point,
            Point {
                tick: 42,
                elapsed: 336
            }
        );
        r.restart(42, seek, Speed::Half);
        assert!(r.decode(&d).is_none());
        let again = Destination {
            after: AfterSeek::Compare { inspect: true },
            ..seek
        };
        r.restart(42, again, Speed::Half);
        let (speed, seek) = r.decode(&d).unwrap();
        assert_eq!(speed, Speed::Half);
        assert!(seek.restarted && seek.after.compare() && seek.after.inspect());
        assert!(seek.compare_at(again.point, 42));
        assert!(!seek.compare_at(
            Point {
                tick: 42,
                elapsed: 337
            },
            42
        ));
        assert!(!seek.compare_at(again.point, 41));
        for bad in [
            Request { back: 41, ..r },
            Request { back: 43, ..r },
            Request { from: 201, ..r },
            Request { inspect: 4, ..r },
            Request { back: 0, ..r },
            Request { rate: 5, ..r },
            Request { selected: 2, ..r },
        ] {
            assert!(bad.decode(&d).is_none());
        }
    }

    #[test]
    fn zero_clock_does_not_establish_a_pacing_deadline() {
        let mut pacing = Pacing::default();
        for now in [0, 0, 1] {
            assert_eq!(pacing.delay(now, 8, Speed::Normal), 0);
        }
        assert_eq!(pacing.delay(2, 8, Speed::Normal), 25);
    }

    #[test]
    fn speeds_accumulate_sub_milliseconds_without_mutating_the_recorded_time() {
        for speed in Speed::ALL {
            assert_eq!(speed.advance(false).advance(true), speed);
            assert!(!speed.label().to_bytes().is_empty());
            let mut view = Playback {
                speed,
                ..Playback::default()
            };
            assert_eq!(view.silent(), speed != Speed::Normal);
            let mut wall = 100;
            for tick in 1..=751 {
                view.step(tick, 8, true, wall);
                wall += u64::from(view.pacing.delay(wall, 8, speed));
            }
            assert_eq!(view.head.elapsed, 751 * 8);
            assert_eq!(wall - 100, speed.duration(750 * 8) / SECOND);
            assert_eq!(view.pacing.delay(wall + 101, 8, speed), 0);
        }
    }

    #[test]
    fn pause_during_fast_travel_forces_a_complete_frame_even_between_previews() {
        let mut view = Playback {
            destination: Destination {
                point: Point {
                    tick: 901,
                    elapsed: 7208,
                },
                ..Destination::default()
            },
            ..Playback::default()
        };
        view.step(1, 8, true, 0);
        assert_eq!(view.picture(1, true, 1), Picture::Preview);
        view.step(2, 8, true, 12);
        assert_eq!(view.picture(2, true, 13), Picture::Hidden);
        view.request_pause(true, true);
        assert!(view.pause && view.mark && !view.cancel);
        assert!(!view.pause_before(3));
        view.step(3, 8, true, 14);
        assert_eq!(view.armed_tick, 3);
        assert_eq!(view.picture(3, true, 15), Picture::Pause);
        assert!(view.pause_before(4));
    }

    #[test]
    fn original_preserves_its_software_picture_during_a_suppressed_swap() {
        let mut view = Playback {
            destination: Destination {
                point: Point {
                    tick: 100,
                    elapsed: 800,
                },
                ..Destination::default()
            },
            next_preview: 200,
            ..Playback::default()
        };
        view.step(10, 8, false, 100);
        assert!(view.omitted && !view.destination.outside_cache(view.head));
        view.step(11, 8, true, 100);
        assert_eq!(view.picture(11, true, 100), Picture::Normal);
        view.step(100, 8, true, 120);
        assert_eq!(view.picture(100, true, 120), Picture::Pause);
    }

    #[test]
    fn an_exact_bookmark_stops_before_a_later_input_and_never_redirects() {
        let d = details();
        let mut view = Playback {
            destination: Destination::start(&d, 1).unwrap(),
            ..Playback::default()
        };
        view.step(42, 336, true, 123);
        assert!(view.silent() && view.pause_before(43));
        let mut history = History::new();
        assert!(view.fallback(&history).is_none());
        history.remember(Point {
            tick: 40,
            elapsed: 320,
        });
        history.remember(Point {
            tick: 41,
            elapsed: 320,
        });
        assert!(view.fallback(&history).is_none());
        view.destination.bookmark = 0;
        assert_eq!(
            view.fallback(&history),
            Some(Point {
                tick: 41,
                elapsed: 320
            })
        );
        view.destination.restarted = true;
        assert!(view.fallback(&history).is_none());
        view.head.tick = 0;
        view.request_pause(true, false);
        assert!(!view.cancel);
        view.destination = Destination::default();
        view.request_pause(true, false);
        assert!(view.cancel);
    }
}
