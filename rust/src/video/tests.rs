use super::*;
use std::cell::{Cell, RefCell};

#[test]
fn each_directory_has_an_independent_pc_path_limit() {
    assert_eq!(PATH_BYTES, 1024);
    for name in [&[][..], &[b'x'; REQUEST_BYTES]] {
        assert!(!locate(name, |_| panic!("unexpected probe")));
    }
    let mut attempts = Vec::new();
    assert!(locate(b"credits.mpg", |directory| {
        attempts.push(directory);
        directory == Directory::MediaVideo
    }));
    assert_eq!(attempts, [Directory::Movies, Directory::MediaVideo]);
    assert!(locate(b"intro.mpg", |directory| {
        assert_eq!(directory, Directory::Movies);
        true
    }));
}

#[test]
fn only_the_exact_panel_and_matching_help_request_route_to_the_guide() {
    let pick = |w, h, automatic, help| presentation(b"CWRules.Mpg", w, h, automatic, help);
    let cw = Some(b"cwrules.mpg".as_slice());
    for (w, h) in [(640, 398), (512, 398), (640, 288)] {
        assert_eq!(pick(w, h, false, cw), Presentation::Automatic);
    }
    assert_eq!(pick(512, 288, true, cw), Presentation::Automatic);
    assert_eq!(pick(512, 288, false, None), Presentation::Briefing);
    assert_eq!(
        pick(512, 288, false, Some(b"multibrf.mpg")),
        Presentation::Briefing
    );
    assert_eq!(
        pick(512, 288, false, cw),
        Presentation::Help { campaign: true }
    );
    assert_eq!(
        presentation(b"multibrf.mpg", 512, 288, false, Some(b"MULTIBRF.MPG")),
        Presentation::Help { campaign: false }
    );
}

struct Menu {
    actions: RefCell<Vec<&'static str>>,
    allow: bool,
    play: bool,
}
impl Menu {
    fn visit(kind: Presentation, found: bool, allow: bool, play: bool) -> Vec<&'static str> {
        let menu = Self {
            actions: RefCell::default(),
            allow,
            play,
        };
        kind.show(&menu, found);
        menu.actions.into_inner()
    }
}
impl Presenter for Menu {
    fn guide(&self, campaign: bool, video: bool) -> bool {
        assert!(!campaign);
        self.actions
            .borrow_mut()
            .push(if video { "ask" } else { "guide" });
        self.allow
    }
    fn play(&self) -> bool {
        self.actions.borrow_mut().push("play");
        self.play
    }
    fn unavailable(&self, found: bool) {
        self.actions
            .borrow_mut()
            .push(if found { "failed" } else { "missing" });
    }
    fn missing_guide(&self, campaign: bool) {
        assert!(!campaign);
        self.actions.borrow_mut().push("help missing");
    }
    fn notice(&self, found: bool) {
        self.actions
            .borrow_mut()
            .push(if found { "cannot play" } else { "copy file" });
    }
}

#[test]
fn failed_briefings_explain_the_failure_but_automatic_clips_never_block() {
    use Presentation::*;
    assert_eq!(Menu::visit(Automatic, false, true, true), ["missing"]);
    assert_eq!(
        Menu::visit(Automatic, true, true, false),
        ["play", "failed"]
    );
    assert_eq!(
        Menu::visit(Briefing, false, true, true),
        ["missing", "copy file"]
    );
    assert_eq!(
        Menu::visit(Briefing, true, true, false),
        ["play", "failed", "cannot play"]
    );
    let help = Help { campaign: false };
    assert_eq!(Menu::visit(help, true, false, true), ["ask"]);
    assert_eq!(Menu::visit(help, true, true, true), ["ask", "play"]);
    assert_eq!(
        Menu::visit(help, false, true, true),
        ["missing", "help missing", "guide"]
    );
    assert_eq!(
        Menu::visit(help, true, true, false),
        ["ask", "play", "failed", "help missing", "guide"]
    );
}

#[test]
fn lead_and_initial_wait_use_different_bounds() {
    let short = Audio::new(-1, 48000, 0.008);
    assert_eq!(
        (short.gain, short.lead_seconds, short.first_buffer_ms),
        (0.0, 0.048, 32)
    );
    let large = Audio::new(700, 48000, 10.0);
    assert_eq!(
        (large.gain, large.lead_seconds, large.first_buffer_ms),
        (1.0, 0.524, 524)
    );
    let long = Audio::new(63, 44100, 16384.0 / 44100.0);
    assert_eq!(long.first_buffer_ms, 397);
    assert_eq!(long.gain, 63.0 / 127.0);
}

#[derive(Clone, Copy)]
struct Step {
    now: u32,
    result: Option<Frame>,
    input: Input,
}
fn step(now: u32, shown: bool, ended: bool) -> Step {
    Step {
        now,
        result: Some(Frame {
            shown,
            ended,
            pending: false,
        }),
        input: Input::Idle,
    }
}

struct Clip<'a> {
    steps: &'a [Step],
    deltas: Vec<f64>,
    checks: Cell<usize>,
    polls: Cell<usize>,
    pending: bool,
    drive: bool,
}
impl<'a> Clip<'a> {
    fn new(steps: &'a [Step]) -> Self {
        Self {
            steps,
            deltas: Vec::new(),
            checks: Cell::default(),
            polls: Cell::default(),
            pending: true,
            drive: true,
        }
    }
}
impl Playback for Clip<'_> {
    fn ticks(&self) -> u32 {
        self.steps[self.deltas.len()].now
    }
    fn advance(&mut self, seconds: f64, check_audio: bool) -> Option<Frame> {
        self.deltas.push(seconds);
        let mut frame = self.steps[self.deltas.len() - 1].result?;
        if frame.ended && check_audio {
            self.checks.set(self.checks.get() + 1);
            frame.pending = self.pending;
        }
        Some(frame)
    }
    fn drive(&self) -> bool {
        self.drive
    }
    fn input(&self, wait_ms: i32) -> Input {
        assert_eq!(wait_ms, 5);
        self.polls.set(self.polls.get() + 1);
        self.steps[self.deltas.len() - 1].input
    }
}

#[test]
fn waiting_for_first_buffer_keeps_input_live_across_tick_wrap() {
    let steps = [
        step(u32::MAX, true, true),
        step(0, false, true),
        step(19, false, true),
    ];
    let mut clip = Clip::new(&steps);
    assert_eq!(play(&mut clip, u32::MAX, 20), Reason::End);
    assert_eq!(clip.deltas, [0.001, 0.001, 0.019]);
    assert_eq!((clip.checks.get(), clip.polls.get()), (2, 2));
    let mut drained = Clip::new(&steps);
    drained.pending = false;
    assert_eq!(play(&mut drained, u32::MAX, 20), Reason::End);
    assert_eq!(drained.polls.get(), 0);
}

#[test]
fn progress_timeout_follows_a_successful_render_and_caps_the_decoder_delta() {
    let steps = [
        step(2010, true, false),
        step(3510, false, false),
        step(3511, false, false),
    ];
    let mut clip = Clip::new(&steps);
    assert_eq!(play(&mut clip, 10, 0), Reason::Error);
    assert_eq!(clip.deltas, [0.25, 0.25, 0.001]);
    assert_eq!(clip.polls.get(), 2);
    assert_eq!(
        play(&mut Clip::new(&[step(1, false, true)]), 1, 0),
        Reason::Error
    );
    let mut failed = step(1, false, false);
    failed.result = None;
    assert_eq!(play(&mut Clip::new(&[failed]), 1, 0), Reason::Error);
    let mut lost = Clip::new(&steps);
    lost.drive = false;
    assert_eq!(play(&mut lost, 10, 0), Reason::Error);
    assert_eq!(lost.polls.get(), 0);
}

#[test]
fn repeated_or_alt_keys_do_not_consume_the_skip() {
    use Input::*;
    for (input, reason) in [
        (Close, Reason::Quit),
        (LeftButton, Reason::Click),
        (
            SkipKey {
                repeat: false,
                alt: false,
            },
            Reason::Key,
        ),
    ] {
        let mut steps = [
            step(5, true, true),
            step(6, false, true),
            step(7, false, true),
        ];
        steps[0].input = SkipKey {
            repeat: true,
            alt: false,
        };
        steps[1].input = SkipKey {
            repeat: false,
            alt: true,
        };
        steps[2].input = input;
        let mut clip = Clip::new(&steps);
        assert_eq!(play(&mut clip, 5, 50), reason);
        assert_eq!(clip.polls.get(), 3);
    }
    assert_eq!(
        [
            Reason::Error,
            Reason::End,
            Reason::Key,
            Reason::Click,
            Reason::Quit
        ]
        .map(Reason::name),
        ["error", "end", "key", "click", "quit"]
    );
}

#[test]
fn menu_and_fullscreen_clips_truncate_each_axis_independently() {
    let briefing = super::Clip {
        x: 64,
        y: 96,
        w: 512,
        h: 288,
    };
    assert_eq!(briefing.fit([11, 23, 853, 479]), [96, 118, 682, 287]);
    let intro = super::Clip {
        x: 0,
        y: 41,
        w: 640,
        h: 398,
    };
    assert_eq!(intro.fit([0, 0, 640, 480]), [0, 41, 640, 398]);
    assert_eq!(intro.fit([0, 0, 1920, 1080]), [92, 0, 1736, 1079]);
}

#[test]
fn the_clip_gain_scales_every_channel_before_conversion() {
    let mut samples = [-1.0, 0.5, 0.25, -0.75];
    Audio::scale(&mut samples, 0.5);
    assert_eq!(samples, [-0.5, 0.25, 0.125, -0.375]);
}
