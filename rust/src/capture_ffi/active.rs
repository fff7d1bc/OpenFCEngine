//! The game thread owns recording preferences and the current output.
//! Its only synchronization with the disk worker is through the queue
//! and the join. Opening a file or waiting for a flush holds no state lock.
use super::{CAPTURE, writer::Writer};
use crate::{capture::choice::Choice, exclusive::State};

struct Recorder {
    choice: Choice,
    playback: bool,
    failed: bool,
    output: Option<Writer>,
}

static RECORDER: State<Recorder> = State::new(Recorder {
    choice: Choice::Off,
    playback: false,
    failed: false,
    output: None,
});

fn edit<T>(f: impl FnOnce(&mut Recorder) -> T) -> T {
    RECORDER.try_with(f).expect("recursive recorder access")
}

pub(crate) fn launch(playback: bool, forced: bool) {
    edit(|s| {
        s.playback = playback;
        s.choice = Choice::from_settings(forced.into(), playback);
    });
}

pub(crate) fn policy() -> i32 {
    edit(|s| s.choice.setting())
}

pub(crate) fn configure(policy: i32) {
    let policy = edit(|s| {
        s.choice = Choice::from_settings(policy, s.playback);
        s.choice.setting()
    });
    crate::log!("record matches={policy}");
}

pub(crate) fn answer(yes: i32) {
    if edit(|s| s.choice.answer(yes != 0)) {
        crate::log!("record answer={}", i32::from(yes != 0));
    }
}

pub(crate) fn enabled() -> bool {
    edit(|s| s.choice.enabled())
}

pub(crate) fn is_open() -> bool {
    edit(|s| s.output.is_some())
}

pub(crate) fn status() -> i32 {
    let (active, failed) = edit(|s| (s.output.is_some(), s.failed));
    if failed || active && CAPTURE.report(None).failed != 0 {
        -1
    } else {
        active.into()
    }
}

// A failed writer remains visible until leaving this mission. Clear the
// message on the next visit even if that visit is deliberately skipped.
pub(crate) fn clear_error() {
    edit(|s| s.failed = false);
}

pub(crate) fn start(visit: u32, retain: bool) -> bool {
    if is_open() {
        return false;
    }
    let output = Writer::start(visit, retain);
    edit(|s| {
        s.failed = output.is_none();
        s.output = output;
        !s.failed
    })
}

pub(crate) fn finish() {
    if let Some(output) = edit(|s| s.output.take()) {
        let failed = !output.join();
        edit(|s| s.failed = failed);
    }
}

pub(crate) fn path() -> Option<[u8; 256]> {
    edit(|s| s.output.as_ref().map(Writer::file_name))
}
