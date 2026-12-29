//! A Help action and a briefing can request the same clip. The request
//! determines the fallback. The media clock starts after audio priming
//! and stays independent of the paused game and replay timelines.

#[cfg(test)]
mod tests;

pub const REQUEST_BYTES: usize = 264;
pub const PATH_BYTES: usize = 1024;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Directory {
    Movies,
    MediaVideo,
}

pub fn locate(name: &[u8], mut probe: impl FnMut(Directory) -> bool) -> bool {
    !name.is_empty()
        && name.len() < REQUEST_BYTES
        && (probe(Directory::Movies) || probe(Directory::MediaVideo))
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Presentation {
    Automatic,
    Briefing,
    Help { campaign: bool },
}

pub fn presentation(
    name: &[u8],
    width: u32,
    height: u32,
    automatic: bool,
    help: Option<&[u8]>,
) -> Presentation {
    if automatic || (width, height) != (512, 288) {
        Presentation::Automatic
    } else if help.is_some_and(|target| name.eq_ignore_ascii_case(target)) {
        Presentation::Help {
            campaign: name.eq_ignore_ascii_case(b"cwrules.mpg"),
        }
    } else {
        Presentation::Briefing
    }
}

pub trait Presenter {
    fn guide(&self, campaign: bool, video: bool) -> bool;
    fn play(&self) -> bool;
    fn unavailable(&self, found: bool);
    fn missing_guide(&self, campaign: bool);
    fn notice(&self, found: bool);
}

impl Presentation {
    pub fn show(self, host: &impl Presenter, found: bool) {
        if let Self::Help { campaign } = self
            && found
            && !host.guide(campaign, true)
        {
            return;
        }
        if found && host.play() {
            return;
        }
        host.unavailable(found);
        match self {
            Self::Automatic => {}
            Self::Briefing => host.notice(found),
            Self::Help { campaign } => {
                host.missing_guide(campaign);
                host.guide(campaign, false);
            }
        }
    }
}

/// Menu movies use a logical 640 by 480 viewport. Standalone movies
/// keep their original display aspect inside the actual output.
#[derive(Clone, Copy)]
pub struct Clip {
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
}

impl Clip {
    pub fn inset(self) -> bool {
        self.w == 512
    }
    pub fn fit(self, [x, y, w, h]: [i32; 4]) -> [i32; 4] {
        let scale = |v: i32, n: i32, d: i32| (i64::from(v) * i64::from(n) / i64::from(d)) as i32;
        if self.inset() {
            return [
                x.wrapping_add(scale(w, self.x, 640)),
                y.wrapping_add(scale(h, self.y, 480)),
                scale(w, self.w, 640),
                scale(h, self.h, 480),
            ];
        }
        let width = w.min(scale(h, self.w, self.h));
        let height = scale(width, self.h, self.w);
        [(w - width) / 2, (h - height) / 2, width, height]
    }
}

#[derive(Clone, Copy, Debug, Default)]
pub struct Audio {
    pub gain: f32,
    pub lead_seconds: f64,
    pub first_buffer_ms: u32,
}

impl Audio {
    pub fn scale(samples: &mut [f32], gain: f32) {
        for sample in samples {
            *sample *= gain;
        }
    }

    pub fn new(volume: i32, rate: i32, period: f64) -> Self {
        // Queue two MPEG audio frames, or a full device period plus one
        // frame. A driver may report a buffer longer than the whole clip.
        const FRAME_SAMPLES: f64 = 1152.0;
        let frame = FRAME_SAMPLES / f64::from(rate);
        let period = period.min(0.5);
        Self {
            gain: volume.clamp(0, 127) as f32 / 127.0,
            lead_seconds: frame + frame.max(period),
            first_buffer_ms: ((period + frame) * 1000.0) as u32,
        }
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Reason {
    Error,
    End,
    Key,
    Click,
    Quit,
}
impl Reason {
    pub fn name(self) -> &'static str {
        match self {
            Self::Error => "error",
            Self::End => "end",
            Self::Key => "key",
            Self::Click => "click",
            Self::Quit => "quit",
        }
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Input {
    Idle,
    Close,
    LeftButton,
    SkipKey { repeat: bool, alt: bool },
}

#[derive(Clone, Copy, Debug, Default)]
pub struct Frame {
    pub shown: bool,
    pub ended: bool,
    pub pending: bool,
}

pub trait Playback {
    fn ticks(&self) -> u32;
    fn advance(&mut self, seconds: f64, check_audio: bool) -> Option<Frame>;
    fn drive(&self) -> bool;
    fn input(&self, wait_ms: i32) -> Input;
}

pub fn play(host: &mut impl Playback, start: u32, first_buffer_ms: u32) -> Reason {
    // The first step is one millisecond even if the host clock has
    // not moved. Tick samples are deliberately truncated to 32 bits.
    let mut last = start.wrapping_sub(1);
    let mut progress = start;
    let mut shown = false;
    loop {
        let now = host.ticks();
        let delta_ms = now.wrapping_sub(last).min(250);
        last = now;
        let waiting = now.wrapping_sub(start) < first_buffer_ms;
        let Some(frame) = host.advance(f64::from(delta_ms) / 1000.0, waiting) else {
            return Reason::Error;
        };
        if frame.shown {
            shown = true;
            progress = now;
        }
        // A very short clip can end before the first audio callback.
        // Leave skip and close responsive while waiting for that period.
        if frame.ended && (!waiting || !frame.pending) {
            return if shown { Reason::End } else { Reason::Error };
        }
        if now.wrapping_sub(progress) > 1500 || !host.drive() {
            return Reason::Error;
        }
        match host.input(5) {
            Input::Close => return Reason::Quit,
            Input::LeftButton => return Reason::Click,
            Input::SkipKey {
                repeat: false,
                alt: false,
            } => return Reason::Key,
            _ => {}
        }
    }
}
