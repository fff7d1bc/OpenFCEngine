use super::*;
use crate::replay::{TRACK, Timeline, review::History, transport::Request};

use std::collections::VecDeque;

impl Positions for (&History, &Timeline) {
    fn latest(&self) -> u32 {
        self.0.latest()
    }
    fn previous(&self) -> u32 {
        self.0.previous()
    }
    fn back(&self, at: Point) -> Point {
        self.0.back(at)
    }
    fn seek(&self, index: usize) -> Option<Point> {
        self.1.point.get(index).copied()
    }
}

enum Input {
    Pick(Choice),
    Inspect(Step),
    Compare(Comparison),
    Close,
}

#[derive(Default)]
struct Fixture {
    inputs: VecDeque<Input>,
    points: Vec<Point>,
    shown: Vec<u32>,
    pauses: Vec<(Point, i32)>,
    messages: Vec<std::ffi::CString>,
    until: Vec<u64>,
    state: Vec<(Speed, u32, bool, u32)>,
}

fn at(tick: u32) -> Point {
    Point {
        tick,
        elapsed: 8 * u64::from(tick),
    }
}
impl Fixture {
    fn new(inputs: impl IntoIterator<Item = Input>) -> Self {
        Self {
            inputs: inputs.into_iter().collect(),
            ..Self::default()
        }
    }
    fn cache(mut self, first: u32, last: u32) -> Self {
        self.points = (first..=last).map(at).collect();
        self
    }
    fn pop(&mut self) -> Input {
        self.inputs.pop_front().expect("unexpected modal input")
    }
}

impl Screen for Fixture {
    fn now(&self) -> u64 {
        1000
    }
    fn bytes(&self) -> usize {
        10
    }
    fn closed(&self) -> bool {
        matches!(self.inputs.front(), Some(Input::Close))
    }
    fn menu(&mut self, view: Menu<'_>) -> Choice {
        assert!(!view.status.to_bytes_with_nul().is_empty());
        assert_eq!(view.elapsed, view.head as u64 * 8);
        assert!(
            view.at.tick <= view.head
                && view.marks.next_row <= view.details.count
                && view.back <= view.at.tick
        );
        if view.at.tick < view.head {
            assert!(view.picture);
        }
        self.state
            .push((view.speed, view.drift, view.edited, view.armed_tick));
        self.pauses.push((view.at, view.focus));
        self.messages.push(view.status.to_owned());
        let Input::Pick(c) = self.pop() else {
            panic!("expected a menu selection")
        };
        c
    }
    fn note(&mut self, text: &mut [u8]) -> bool {
        text[0] = b'!';
        true
    }
    fn compare(&mut self, _: Point, _: u32, _: u32) -> Comparison {
        let Input::Compare(e) = self.pop() else {
            panic!("expected a comparison")
        };
        e
    }
    fn inspect(&mut self, until: u64) -> Step {
        self.until.push(until);
        let Input::Inspect(step) = self.pop() else {
            panic!("expected frame inspection")
        };
        step
    }
    fn previous(&self, tick: u32) -> Option<u32> {
        self.points
            .iter()
            .find(|p| p.tick == tick)
            .map(|p| p.tick.saturating_sub(1))
    }
    fn next(&self, tick: u32) -> Option<Point> {
        self.points.iter().find(|p| p.tick > tick).copied()
    }
    fn show(&mut self, tick: u32) -> Option<Point> {
        let p = self.points.iter().find(|p| p.tick == tick)?;
        self.shown.push(tick);
        Some(*p)
    }
    fn log(&self, _: core::fmt::Arguments<'_>) {}
}

const NO_MARK: Mark = Mark {
    tick: 0,
    elapsed: 0,
    text: [0; NOTE + 1],
};
fn edits() -> Edits {
    Edits {
        count: 0,
        drift: 0,
        marks: [NO_MARK; MARKS],
    }
}
struct Scene {
    details: Details,
    edits: Edits,
    history: History,
    index: Timeline,
    playback: Playback,
}
impl Scene {
    fn new() -> Self {
        let mut history = History::new();
        let mut index = Timeline {
            point: [Point::default(); TRACK + 1],
            last: Point::default(),
            duration: 8000,
            ticks: 1000,
            next: 0,
        };
        for tick in 1..=1000 {
            index.advance(tick, 8);
            if tick <= 900 {
                history.remember(at(tick));
            }
        }
        index.finish().unwrap();
        Self {
            details: Details {
                count: 0,
                total: 0,
                ticks: 1000,
                custom_bytes: 0,
                elapsed: 8000,
                marks: [NO_MARK; MARKS],
            },
            edits: edits(),
            history,
            index,
            playback: Playback {
                head: at(900),
                ..Default::default()
            },
        }
    }

    fn run(&mut self, screen: &mut Fixture) -> Leave {
        let reached = self.playback.destination.in_progress();
        let mut review = Review {
            positions: &(&self.history, &self.index),
            details: &mut self.details,
            edits: &mut self.edits,
            prior: false,
            playback: &mut self.playback,
        };
        review.run(screen, 900, reached)
    }
}

use Input::{Compare, Inspect, Pick};
#[test]
fn record_at_cursor_then_play_to_head_without_advancing_the_world() {
    let mut scene = Scene::new();
    let mut screen = Fixture::new([
        Pick(Choice::Seek(898)),
        Pick(Choice::Note),
        Pick(Choice::Speed {
            rate: Speed::Double,
            focus: 6,
        }),
        Pick(Choice::Resume),
        Inspect(Step::Play),
        Inspect(Step::Play),
    ])
    .cache(890, 900);
    assert!(matches!(scene.run(&mut screen), Leave::Resume));
    assert_eq!(screen.shown, [898, 899]);
    assert_eq!(screen.until, [1014, 1027]);
    assert_eq!(screen.pauses.last(), Some(&(at(898), 6)));
    assert_eq!(scene.playback.head, at(900));
    let note = &scene.edits.pending().unwrap()[0];
    assert_eq!((note.tick, note.elapsed, note.text[0]), (898, 7184, b'!'));
    assert_eq!(scene.details.marks[0].tick, 898);
    assert!(scene.playback.silent());
}

#[test]
fn prior_snapshot_is_resimulated_when_evicted_or_another_backend_is_needed() {
    let mut scene = Scene::new();
    let mut screen = Fixture::new([Pick(Choice::Frame), Inspect(Step::Rewind)]).cache(850, 900);
    let Leave::Restart(d) = scene.run(&mut screen) else {
        panic!()
    };
    assert_eq!(d.point, at(712));
    assert_eq!(d.after, AfterSeek::Inspect);
    let mut screen = Fixture::new([
        Pick(Choice::Frame),
        Inspect(Step::Previous),
        Inspect(Step::Compare),
        Compare(Comparison::Restart),
    ])
    .cache(850, 900);
    let Leave::Restart(d) = scene.run(&mut screen) else {
        panic!()
    };
    assert_eq!(d.point, at(899));
    assert_eq!(d.after, AfterSeek::Compare { inspect: true });
    let mut request = Request::default();
    request.restart(900, d, scene.playback.speed);
    assert_eq!(request.decode(&scene.details).unwrap().1.point, d.point);
}

#[test]
fn exact_comparison_does_not_loop_on_an_unmatched_picture() {
    let mut scene = Scene::new();
    scene.playback.destination = Destination {
        point: Point {
            tick: 900,
            elapsed: 7201,
        },
        after: AfterSeek::Compare { inspect: true },
        ..Destination::default()
    };
    let mut screen = Fixture::new([Pick(Choice::Resume)]);
    assert!(matches!(scene.run(&mut screen), Leave::Resume));
    assert_eq!(screen.pauses.len(), 1);
    assert!(!scene.playback.destination.in_progress());
    for r in [Comparison::Done, Comparison::Unavailable, Comparison::Stop] {
        let mut screen = Fixture::new([Pick(Choice::Compare), Compare(r), Pick(Choice::Resume)]);
        assert_eq!(
            matches!(scene.run(&mut screen), Leave::Stop),
            r == Comparison::Stop
        );
    }
}

#[test]
fn jump_or_single_step_only_requests_the_next_input() {
    let mut scene = Scene::new();
    let mut screen = Fixture::new([
        Pick(Choice::Focus(5)),
        Pick(Choice::Frame),
        Inspect(Step::Forward),
    ]);
    assert!(matches!(scene.run(&mut screen), Leave::Resume));
    assert_eq!(screen.pauses.last(), Some(&(at(900), 5)));
    assert_eq!(scene.playback.destination.after, AfterSeek::Inspect);
    assert_eq!(scene.playback.destination.point.tick, 901);
    let mut screen = Fixture::new([Inspect(Step::Back), Pick(Choice::Seek(990))]);
    assert!(matches!(scene.run(&mut screen), Leave::Resume));
    assert_eq!(scene.playback.destination.point, at(990));
    assert_eq!(scene.playback.head, at(900));
}

#[test]
fn new_edits_travel_once_and_first_difference_survives_multiple_children() {
    let mut pending = edits();
    let mut child = edits();
    child.count = 1;
    child.marks[0].tick = 88;
    assert!(child.first_difference(90));
    assert!(!child.first_difference(91));
    assert!(pending.collect(&child));
    child.drift = 40;
    child.marks[0].tick = 10;
    assert!(pending.collect(&child));
    assert_eq!(pending.drift, 40);
    assert_eq!(pending.count, 2);
    child.count = MARKS as u32;
    assert!(!pending.collect(&child));
    assert_eq!(pending.count, 2);
    assert_eq!(pending.marks[1].tick, 10);
    let mut scene = Scene::new();
    let mut screen = Fixture::new([Input::Close]);
    assert!(matches!(scene.run(&mut screen), Leave::Stop));
}

#[test]
fn inspect_reports_edits_and_resumes_at_the_same_speed_after_an_unavailable_frame() {
    for step in [Step::Note, Step::Mark] {
        let mut scene = Scene::new();
        scene.edits.first_difference(410);
        let mut screen = Fixture::new([
            Pick(Choice::Frame),
            Inspect(step),
            Pick(Choice::Frame),
            Inspect(Step::Unavailable),
            Pick(Choice::Next),
            Pick(Choice::Stop),
        ])
        .cache(890, 900);
        assert!(matches!(scene.run(&mut screen), Leave::Stop));
        assert_eq!(screen.state[0], (Speed::Normal, 410, false, 0));
        assert_eq!(screen.state.last(), Some(&(Speed::Normal, 410, true, 0)));
        assert_eq!(scene.edits.count, 1);
    }
}
#[test]
fn pacing_round_trips_the_existing_deadline_between_polls() {
    for deadline in [0, 1000, 910_000] {
        assert_eq!(Pacing::from_deadline(deadline).deadline(), deadline);
    }
}

#[test]
fn interrupting_cached_play_marks_the_displayed_frame_and_keeps_quarter_speed() {
    let mut scene = Scene::new();
    let mut screen = Fixture::new([
        Pick(Choice::Speed {
            rate: Speed::Quarter,
            focus: 4,
        }),
        Pick(Choice::Seek(896)),
        Pick(Choice::Resume),
        Inspect(Step::Play),
        Inspect(Step::Note),
        Pick(Choice::Back),
    ])
    .cache(890, 900);
    let Leave::Restart(destination) = scene.run(&mut screen) else {
        panic!("rewinding beyond the cached pictures needs a new viewer")
    };
    assert_eq!(screen.shown, [896, 897]);
    assert_eq!(screen.until, [1107, 1214]);
    assert_eq!(screen.messages.last().unwrap().as_c_str(), c"NOTE ADDED.");
    let mark = &scene.edits.pending().unwrap()[0];
    assert_eq!((mark.tick, mark.elapsed, mark.text[0]), (897, 7176, b'!'));
    let mut request = Request::default();
    request.restart(900, destination, scene.playback.speed);
    let (speed, seek) = request.decode(&scene.details).unwrap();
    assert_eq!((speed, seek.point), (Speed::Quarter, at(709)));
    assert_eq!(seek.after, AfterSeek::Pause);
    assert_eq!(scene.playback.head, at(900));
    assert!(!scene.playback.destination.in_progress());
}

#[test]
fn a_cached_bookmark_survives_comparison_restart_with_its_own_clock() {
    let mut scene = Scene::new();
    assert!(scene.details.merge(&[Mark {
        tick: 897,
        elapsed: at(897).elapsed,
        ..NO_MARK
    }]));
    let mut screen = Fixture::new([
        Pick(Choice::Seek(890)),
        Pick(Choice::Next),
        Pick(Choice::Compare),
        Compare(Comparison::Restart),
        // The old viewer can close as soon as it hands off the request.
        Input::Close,
    ])
    .cache(890, 900);
    let Leave::Restart(d) = scene.run(&mut screen) else {
        panic!("expected an exact request for the other renderer")
    };
    assert_eq!(screen.shown, [890, 897]);
    assert_eq!((d.point, d.bookmark), (at(897), 1));
    assert_eq!(d.after, AfterSeek::Compare { inspect: false });
    assert!(d.restarted);
    assert_eq!(scene.playback.head, at(900));
}

#[test]
fn inspection_stops_at_the_last_frame_and_close_wins_over_pending_input() {
    let mut scene = Scene::new();
    scene.details.ticks = 900;
    let mut screen = Fixture::new([
        Pick(Choice::Frame),
        Inspect(Step::Compare),
        Compare(Comparison::Done),
        Inspect(Step::Forward),
        Pick(Choice::Seek(900)),
        Pick(Choice::Mark),
        Input::Close,
    ]);
    assert!(matches!(scene.run(&mut screen), Leave::Stop));
    assert_eq!(screen.until, [0, 0]);
    assert_eq!(screen.messages[1].as_c_str(), c"LAST FRAME.");
    assert_eq!(screen.messages[2].as_c_str(), c"ALREADY HERE.");
    assert_eq!(scene.edits.count, 0);
    assert!(!scene.playback.destination.in_progress());
    let mut screen =
        Fixture::new([Pick(Choice::Frame), Inspect(Step::Previous), Input::Close]).cache(890, 900);
    assert!(matches!(scene.run(&mut screen), Leave::Stop));
    assert!(screen.shown.is_empty());
}
