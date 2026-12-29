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
    Speed(Speed),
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

enum Mode {
    Menu(i32),
    Inspect,
    Play(u64),
    Compare { inspect: bool },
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

    pub fn run(&mut self, screen: &mut impl Screen, head: u32, reached: bool) -> Leave {
        let mut at = Point {
            tick: head,
            elapsed: self.playback.head.elapsed,
        };
        let p = &mut *self.playback;
        let seek = core::mem::take(&mut p.destination);
        let mut selected = if reached { seek.bookmark } else { 0 };
        let mut status = if reached && head > seek.point.tick && selected == 0 {
            c"NEXT AVAILABLE FRAME."
        } else if seek.restarted && reached {
            c"REWOUND."
        } else if selected != 0 {
            c"BOOKMARK REACHED."
        } else {
            c""
        };
        let mut mode = match (reached, seek.after) {
            (true, AfterSeek::Inspect) => Mode::Inspect,
            (true, AfterSeek::Compare { inspect })
                if seek.compare_at(at, self.positions.latest()) =>
            {
                Mode::Compare { inspect }
            }
            (true, AfterSeek::Compare { .. }) => {
                status = c"NO MATCHING PICTURE AT THE REQUESTED TICK.";
                Mode::Menu(0)
            }
            _ => Mode::Menu(0),
        };
        p.pause = false;
        p.next_preview = 0;
        p.pacing = Pacing::default();
        if core::mem::take(&mut p.mark) && self.add(screen, at, false) {
            status = c"BOOKMARK ADDED.";
        }

        while !screen.closed() {
            let back = self.positions.back(at);
            let mut dest = Destination {
                point: Point {
                    tick: 0,
                    elapsed: at.elapsed,
                },
                ..Destination::default()
            };
            let mut inspect = false;
            let mut action = match core::mem::replace(&mut mode, Mode::Menu(0)) {
                Mode::Compare { inspect: keep } => {
                    inspect = keep;
                    Choice::Compare
                }
                Mode::Inspect => Choice::Frame,
                Mode::Play(time) => {
                    mode = Mode::Play(time);
                    Choice::Frame
                }
                Mode::Menu(focus) => {
                    let marks = self.details.bookmarks(at.tick, selected);
                    let next = marks.next_row;
                    let pick = screen.menu(Menu {
                        at,
                        head,
                        status,
                        marks,
                        back: back.tick,
                        focus,
                        speed: self.playback.speed,
                        details: self.details,
                        drift: self.edits.drift,
                        edited: self.prior || self.edits.count != 0,
                        picture: at.tick != head || at.tick == self.positions.latest(),
                        armed_tick: self.playback.armed_tick,
                        elapsed: self.playback.head.elapsed,
                    });
                    if screen.closed() {
                        return Leave::Stop;
                    }
                    match pick {
                        Choice::Resume if at.tick == head => return Leave::Resume,
                        Choice::Resume => {
                            mode = Mode::Play(screen.now() * SECOND);
                            screen.log(format_args!(
                                "viewer review play from={} to={} speed={}",
                                at.tick,
                                head,
                                speed_label(self.playback.speed)
                            ));
                            continue;
                        }
                        Choice::Speed(rate) => {
                            mode = Mode::Menu(4);
                            if self.playback.speed != rate {
                                self.playback.speed = rate;
                                screen.log(format_args!(
                                    "viewer speed={} tick={}",
                                    speed_label(rate),
                                    at.tick
                                ));
                            }
                            continue;
                        }
                        Choice::Focus(n) => {
                            mode = Mode::Menu(n);
                            continue;
                        }
                        Choice::Stop => return Leave::Stop,
                        Choice::Next => {
                            if next == 0 {
                                continue;
                            }
                            dest.bookmark = next;
                            dest.point = Point {
                                tick: self.details.mark_tick(next),
                                elapsed: self.details.marks[(next - 1) as usize].elapsed,
                            };
                        }
                        Choice::Seek(index) => {
                            let Some(to) = self.positions.seek(index) else {
                                continue;
                            };
                            screen.log(format_args!(
                                "viewer seek from={} target={} position={} speed={}",
                                at.tick,
                                to.tick,
                                index,
                                speed_label(self.playback.speed)
                            ));
                            if to.tick == at.tick {
                                status = c"ALREADY HERE.";
                                continue;
                            }
                            dest.point = to;
                        }
                        _ => {}
                    }
                    pick
                }
            };
            if action == Choice::Frame {
                let next = screen.next(at.tick);
                let until = if let Mode::Play(ref mut time) = mode {
                    let Some(next) = next else {
                        return Leave::Resume;
                    };
                    *time += self
                        .playback
                        .speed
                        .duration(next.elapsed.saturating_sub(at.elapsed));
                    time.div_ceil(SECOND)
                } else {
                    0
                };
                let step = screen.inspect(until);
                if screen.closed() {
                    return Leave::Stop;
                }
                if step != Step::Play {
                    mode = Mode::Menu(0);
                }
                match step {
                    Step::Forward | Step::Play => {
                        inspect = step == Step::Forward;
                        if at.tick == head {
                            if head < self.details.ticks {
                                self.playback.destination = Destination {
                                    point: Point {
                                        tick: head + 1,
                                        elapsed: 0,
                                    },
                                    after: AfterSeek::Inspect,
                                    ..Destination::default()
                                };
                                return Leave::Resume;
                            }
                            status = c"LAST FRAME.";
                            continue;
                        }
                        if let Some(next) = next {
                            if matches!(mode, Mode::Play(_)) && next.tick == head {
                                screen.log(format_args!("viewer review caught up tick={head}"));
                                return Leave::Resume;
                            }
                            dest.point.tick = next.tick;
                        }
                    }
                    Step::Previous => {
                        dest.point.tick = screen
                            .previous(at.tick)
                            .unwrap_or(self.positions.previous());
                        if dest.point.tick == 0 {
                            status = c"FIRST FRAME.";
                            continue;
                        }
                        inspect = true;
                    }
                    Step::Rewind => {
                        if back.tick == 0 {
                            status = c"FIRST FRAME.";
                            continue;
                        }
                        action = Choice::Back;
                        inspect = true;
                    }
                    Step::Compare => {
                        inspect = true;
                        action = Choice::Compare;
                    }
                    Step::Note => action = Choice::Note,
                    Step::Mark => action = Choice::Mark,
                    Step::Unavailable => {
                        status = c"FRAME UNAVAILABLE.";
                        continue;
                    }
                    Step::Back => {
                        status = c"";
                        continue;
                    }
                }
            }
            match action {
                Choice::Compare => {
                    match screen.compare(at, head, self.playback.armed_tick) {
                        Comparison::Done => {
                            status = c"";
                            if inspect {
                                mode = Mode::Inspect;
                            }
                        }
                        Comparison::Unavailable => status = c"THIS FRAME CANNOT BE COMPARED.",
                        Comparison::Stop => return Leave::Stop,
                        Comparison::Restart => {
                            return Leave::Restart(Destination {
                                point: at,
                                bookmark: selected,
                                after: AfterSeek::Compare { inspect },
                                restarted: true,
                            });
                        }
                    }
                    continue;
                }
                Choice::Mark | Choice::Note => {
                    if self.add(screen, at, action == Choice::Note) {
                        status = if action == Choice::Note {
                            c"NOTE ADDED."
                        } else {
                            c"BOOKMARK ADDED."
                        };
                        selected = 0;
                    } else {
                        status = c"";
                    }
                    continue;
                }
                Choice::Back => dest.point = back,
                _ => {}
            }
            let want = dest.point.tick;
            if want > head {
                self.playback.destination = dest;
                return Leave::Resume;
            }
            if let Some(shown) = screen.show(want) {
                if !matches!(mode, Mode::Play(_)) {
                    screen.log(format_args!(
                        "viewer recent from={} target={} inspect={} speed={} bytes={}",
                        at.tick,
                        want,
                        u8::from(inspect),
                        speed_label(self.playback.speed),
                        screen.bytes()
                    ));
                    screen.log(format_args!("viewer paused tick={want} target=1"));
                }
                if inspect {
                    mode = Mode::Inspect;
                }
                at = shown;
                selected = dest.bookmark;
                status = if selected != 0 {
                    c"BOOKMARK REACHED."
                } else if action == Choice::Back {
                    c"REWOUND."
                } else {
                    c""
                };
            } else if want != 0 && want < head {
                dest.restarted = true;
                if inspect {
                    dest.after = AfterSeek::Inspect;
                }
                return Leave::Restart(dest);
            } else {
                status = c"FRAME UNAVAILABLE.";
                mode = Mode::Menu(0);
            }
        }
        Leave::Stop
    }
}

#[cfg(test)]
mod tests;
