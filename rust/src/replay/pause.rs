//! A paused review has two distinct clocks. The simulation stays at
//! `head`. Only the cursor moves through retained pictures. Notes and
//! previews always use the clock of the picture the reviewer can see.
#![forbid(unsafe_code)]
use super::{
    Details, MARKS, Mark, NOTE, Point,
    review::Bookmarks,
    transport::{AfterSeek, Destination, Pacing, Playback, SECOND, Speed},
};
use core::ffi::CStr;

#[repr(C)]
pub struct Edits {
    pub count: u32,
    pub drift: u32,
    pub marks: [Mark; MARKS],
}

impl Edits {
    pub fn first_difference(&mut self, tick: u32) -> bool {
        if tick == 0 || (self.drift != 0 && self.drift <= tick) {
            return false;
        }
        self.drift = tick;
        true
    }

    pub fn collect(&mut self, other: &Self) -> bool {
        let start = self.count as usize;
        let end = start + other.count as usize;
        let Some(slots) = self.marks.get_mut(start..end) else {
            return false;
        };
        slots.copy_from_slice(&other.marks[..slots.len()]);
        self.count = end as u32;
        self.first_difference(other.drift);
        true
    }

    pub fn pending(&self) -> Option<&[Mark]> {
        self.marks.get(..self.count as usize)
    }
}

/// The playback head is stationary during review. A panel needs a few
/// individual positions, never the entire history or input index.
pub trait Positions {
    fn latest(&self) -> u32;
    fn previous(&self) -> u32;
    fn back(&self, at: Point) -> Point;
    fn seek(&self, index: usize) -> Option<Point>;
}

pub struct Review<'a> {
    pub positions: &'a dyn Positions,
    pub details: &'a mut Details,
    pub edits: &'a mut Edits,
    pub prior: bool,
    pub playback: &'a mut Playback,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Choice {
    Resume,
    Mark,
    Note,
    Frame,
    Speed { rate: Speed, focus: i32 },
    Back,
    Compare,
    Next,
    Stop,
    Seek(usize),
    Focus(i32),
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Step {
    Forward,
    Play,
    Previous,
    Rewind,
    Compare,
    Note,
    Mark,
    Back,
    Unavailable,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Comparison {
    Done,
    Unavailable,
    Restart,
    Stop,
}

pub struct Menu<'a> {
    pub at: Point,
    pub head: u32,
    pub status: &'a CStr,
    pub marks: Bookmarks<'a>,
    pub back: u32,
    pub focus: i32,
    pub speed: Speed,
    pub details: &'a Details,
    pub drift: u32,
    pub edited: bool,
    pub picture: bool,
    pub armed_tick: u32,
    pub elapsed: u64,
}

pub trait Screen {
    fn now(&self) -> u64;
    fn bytes(&self) -> usize;
    fn closed(&self) -> bool;
    fn menu(&mut self, menu: Menu<'_>) -> Choice;
    fn note(&mut self, text: &mut [u8]) -> bool;
    fn compare(&mut self, at: Point, head: u32, armed: u32) -> Comparison;
    fn inspect(&mut self, until: u64) -> Step;
    fn previous(&self, tick: u32) -> Option<u32>;
    fn next(&self, tick: u32) -> Option<Point>;
    fn show(&mut self, tick: u32) -> Option<Point>;
    fn log(&self, message: core::fmt::Arguments<'_>);
}

pub enum Leave {
    Resume,
    Restart(Destination),
    Stop,
}

fn speed_label(speed: Speed) -> &'static str {
    speed.label().to_str().unwrap_or_default()
}

/// A mode says which panel needs input next. Playing here visits cached
/// pictures. Only returning to the caller can advance the simulation.
enum Mode {
    Menu(i32),
    Inspect,
    Play(u64),
    Compare { inspect: bool },
    Leave(Leave),
}

struct Cursor {
    head: u32,
    at: Point,
    selected: u32,
    status: &'static CStr,
}

impl Cursor {
    fn message(&mut self, status: &'static CStr) -> Mode {
        self.status = status;
        Mode::Menu(0)
    }

    fn destination(&self, after: AfterSeek) -> Destination {
        Destination {
            point: self.at,
            bookmark: self.selected,
            after,
            restarted: true,
        }
    }

    fn compare(&mut self, screen: &mut impl Screen, armed: u32, inspect: bool) -> Mode {
        match screen.compare(self.at, self.head, armed) {
            Comparison::Done if inspect => {
                self.status = c"";
                Mode::Inspect
            }
            Comparison::Done => self.message(c""),
            Comparison::Unavailable => self.message(c"THIS FRAME CANNOT BE COMPARED."),
            Comparison::Stop => Mode::Leave(Leave::Stop),
            Comparison::Restart => {
                let seek = self.destination(AfterSeek::Compare { inspect });
                Mode::Leave(Leave::Restart(seek))
            }
        }
    }
}

/// A timeline jump comes with its own clock, a step identifies a picture
/// by tick and timed playback also carries the next presentation deadline.
enum Move {
    Jump(Point),
    Bookmark(u32),
    Rewind { inspect: bool },
    Step(u32),
    Play { tick: u32, deadline: u64 },
}

impl Review<'_> {
    fn add(&mut self, screen: &mut impl Screen, at: Point, note: bool) -> bool {
        let d = &mut *self.details;
        if d.total as usize >= MARKS {
            return false;
        }
        let Some(slot) = self.edits.marks.get_mut(self.edits.count as usize) else {
            return false;
        };
        let mut mark = Mark {
            tick: at.tick,
            elapsed: at.elapsed,
            text: [0; NOTE + 1],
        };
        if note && !screen.note(&mut mark.text) {
            return false;
        }
        if !d.merge(core::slice::from_ref(&mark)) {
            return false;
        }
        *slot = mark;
        self.edits.count += 1;
        screen.log(format_args!(
            "viewer bookmark tick={} text={}",
            at.tick,
            u8::from(note)
        ));
        true
    }

    fn begin(&mut self, head: u32, reached: bool) -> (Cursor, Mode) {
        let p = &mut *self.playback;
        let seek = core::mem::take(&mut p.destination);
        p.pause = false;
        p.next_preview = 0;
        p.pacing = Pacing::default();
        let mut cursor = Cursor {
            head,
            at: Point {
                tick: head,
                elapsed: p.head.elapsed,
            },
            selected: 0,
            status: c"",
        };
        if !reached {
            return (cursor, Mode::Menu(0));
        }

        cursor.selected = seek.bookmark;
        cursor.status = if head > seek.point.tick && seek.bookmark == 0 {
            c"NEXT AVAILABLE FRAME."
        } else if seek.restarted {
            c"REWOUND."
        } else if seek.bookmark != 0 {
            c"BOOKMARK REACHED."
        } else {
            c""
        };
        let mode = match seek.after {
            AfterSeek::Pause => Mode::Menu(0),
            AfterSeek::Inspect => Mode::Inspect,
            AfterSeek::Compare { inspect }
                if seek.compare_at(cursor.at, self.positions.latest()) =>
            {
                Mode::Compare { inspect }
            }
            AfterSeek::Compare { .. } => {
                cursor.message(c"NO MATCHING PICTURE AT THE REQUESTED TICK.")
            }
        };
        (cursor, mode)
    }

    fn bookmark(&mut self, screen: &mut impl Screen, cursor: &mut Cursor, note: bool) -> Mode {
        if !self.add(screen, cursor.at, note) {
            return cursor.message(c"");
        }
        cursor.selected = 0;
        cursor.message(if note {
            c"NOTE ADDED."
        } else {
            c"BOOKMARK ADDED."
        })
    }

    fn choose(&self, screen: &mut impl Screen, cursor: &Cursor, focus: i32) -> (Choice, u32) {
        let at = cursor.at;
        let head = cursor.head;
        let marks = self.details.bookmarks(at.tick, cursor.selected);
        let next = marks.next_row;
        let pick = screen.menu(Menu {
            at,
            head,
            status: cursor.status,
            marks,
            back: self.positions.back(at).tick,
            focus,
            speed: self.playback.speed,
            details: self.details,
            drift: self.edits.drift,
            edited: self.prior || self.edits.count != 0,
            picture: at.tick != head || at.tick == self.positions.latest(),
            armed_tick: self.playback.armed_tick,
            elapsed: self.playback.head.elapsed,
        });
        (pick, next)
    }

    fn menu(&mut self, screen: &mut impl Screen, cursor: &mut Cursor, focus: i32) -> Mode {
        let (pick, next) = self.choose(screen, cursor, focus);
        if screen.closed() {
            return Mode::Leave(Leave::Stop);
        }
        let at = cursor.at;
        let head = cursor.head;
        let movement = match pick {
            Choice::Resume if at.tick == head => return Mode::Leave(Leave::Resume),
            Choice::Resume => {
                let start = screen.now() * SECOND;
                screen.log(format_args!(
                    "viewer review play from={} to={} speed={}",
                    at.tick,
                    head,
                    speed_label(self.playback.speed)
                ));
                return Mode::Play(start);
            }
            Choice::Speed { rate, focus } => {
                if self.playback.speed != rate {
                    self.playback.speed = rate;
                    screen.log(format_args!(
                        "viewer speed={} tick={}",
                        speed_label(rate),
                        at.tick
                    ));
                }
                return Mode::Menu(focus);
            }
            Choice::Focus(n) => return Mode::Menu(n),
            Choice::Stop => return Mode::Leave(Leave::Stop),
            Choice::Compare => return Mode::Compare { inspect: false },
            Choice::Frame => return Mode::Inspect,
            Choice::Mark | Choice::Note => {
                return self.bookmark(screen, cursor, pick == Choice::Note);
            }
            Choice::Next if next == 0 => return Mode::Menu(0),
            Choice::Next => Move::Bookmark(next),
            Choice::Back => Move::Rewind { inspect: false },
            Choice::Seek(index) => {
                let Some(to) = self.positions.seek(index) else {
                    return Mode::Menu(0);
                };
                screen.log(format_args!(
                    "viewer seek from={} target={} position={} speed={}",
                    at.tick,
                    to.tick,
                    index,
                    speed_label(self.playback.speed)
                ));
                if to.tick == at.tick {
                    return cursor.message(c"ALREADY HERE.");
                }
                Move::Jump(to)
            }
        };
        self.move_to(screen, cursor, movement)
    }

    fn inspect(
        &mut self,
        screen: &mut impl Screen,
        cursor: &mut Cursor,
        play: Option<u64>,
    ) -> Mode {
        let at = cursor.at;
        let next = screen.next(at.tick);
        let deadline = match (play, next) {
            (Some(_), None) => return Mode::Leave(Leave::Resume),
            (Some(time), Some(p)) => Some(
                time + self
                    .playback
                    .speed
                    .duration(p.elapsed.saturating_sub(at.elapsed)),
            ),
            (None, _) => None,
        };
        let step = screen.inspect(deadline.unwrap_or(0).div_ceil(SECOND));
        if screen.closed() {
            return Mode::Leave(Leave::Stop);
        }

        let movement = match step {
            Step::Forward | Step::Play if at.tick == cursor.head => {
                return self.step_world(cursor);
            }
            Step::Forward | Step::Play => {
                let Some(next) = next else {
                    return cursor.message(c"FRAME UNAVAILABLE.");
                };
                if step == Step::Play
                    && let Some(deadline) = deadline
                {
                    if next.tick == cursor.head {
                        screen.log(format_args!("viewer review caught up tick={}", cursor.head));
                        return Mode::Leave(Leave::Resume);
                    }
                    Move::Play {
                        tick: next.tick,
                        deadline,
                    }
                } else {
                    Move::Step(next.tick)
                }
            }
            Step::Previous => {
                let tick = screen
                    .previous(at.tick)
                    .unwrap_or_else(|| self.positions.previous());
                if tick == 0 {
                    return cursor.message(c"FIRST FRAME.");
                }
                Move::Step(tick)
            }
            Step::Rewind => Move::Rewind { inspect: true },
            Step::Compare => return Mode::Compare { inspect: true },
            Step::Note | Step::Mark => return self.bookmark(screen, cursor, step == Step::Note),
            Step::Unavailable => return cursor.message(c"FRAME UNAVAILABLE."),
            Step::Back => return cursor.message(c""),
        };
        self.move_to(screen, cursor, movement)
    }

    /// The caller consumes exactly one more input and reopens inspection.
    fn step_world(&mut self, cursor: &mut Cursor) -> Mode {
        if cursor.head >= self.details.ticks {
            return cursor.message(c"LAST FRAME.");
        }
        self.playback.destination = Destination {
            point: Point {
                tick: cursor.head + 1,
                elapsed: 0,
            },
            after: AfterSeek::Inspect,
            ..Destination::default()
        };
        Mode::Leave(Leave::Resume)
    }

    fn move_to(&mut self, screen: &mut impl Screen, cursor: &mut Cursor, movement: Move) -> Mode {
        let mut dest = Destination::default();
        let mut status = c"";
        match movement {
            Move::Jump(point) => dest.point = point,
            Move::Bookmark(row) => {
                let Some(mark) = Destination::start(self.details, row) else {
                    return Mode::Menu(0);
                };
                dest = mark;
                status = c"BOOKMARK REACHED.";
            }
            Move::Rewind { inspect } => {
                dest.point = self.positions.back(cursor.at);
                if inspect && dest.point.tick == 0 {
                    return cursor.message(c"FIRST FRAME.");
                }
                status = c"REWOUND.";
            }
            Move::Step(tick) | Move::Play { tick, .. } => {
                dest.point = Point {
                    tick,
                    elapsed: cursor.at.elapsed,
                };
            }
        }
        let tick = dest.point.tick;
        if tick > cursor.head {
            self.playback.destination = dest;
            return Mode::Leave(Leave::Resume);
        }

        let inspect = matches!(movement, Move::Step(_) | Move::Rewind { inspect: true });
        let Some(shown) = screen.show(tick) else {
            if tick == 0 || tick == cursor.head {
                return cursor.message(c"FRAME UNAVAILABLE.");
            }
            dest.restarted = true;
            if inspect {
                dest.after = AfterSeek::Inspect;
            }
            return Mode::Leave(Leave::Restart(dest));
        };
        let from = cursor.at.tick;
        cursor.at = shown;
        cursor.selected = dest.bookmark;
        cursor.status = status;
        if let Move::Play { deadline, .. } = movement {
            return Mode::Play(deadline);
        }
        screen.log(format_args!(
            "viewer recent from={from} target={tick} inspect={} speed={} bytes={}",
            u8::from(inspect),
            speed_label(self.playback.speed),
            screen.bytes()
        ));
        screen.log(format_args!("viewer paused tick={tick} target=1"));
        if inspect {
            Mode::Inspect
        } else {
            Mode::Menu(0)
        }
    }

    pub fn run(&mut self, screen: &mut impl Screen, head: u32, reached: bool) -> Leave {
        let (mut cursor, mut mode) = self.begin(head, reached);
        if core::mem::take(&mut self.playback.mark) && self.add(screen, cursor.at, false) {
            cursor.status = c"BOOKMARK ADDED.";
        }

        loop {
            mode = match mode {
                Mode::Leave(exit) => return exit,
                _ if screen.closed() => return Leave::Stop,
                Mode::Menu(focus) => self.menu(screen, &mut cursor, focus),
                Mode::Inspect => self.inspect(screen, &mut cursor, None),
                Mode::Play(time) => self.inspect(screen, &mut cursor, Some(time)),
                Mode::Compare { inspect } => {
                    cursor.compare(screen, self.playback.armed_tick, inspect)
                }
            };
        }
    }
}

#[cfg(test)]
mod tests;
