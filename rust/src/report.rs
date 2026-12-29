//! A frame report is an explicit player action. Keep timings for the last
//! 96 submissions, including the requested one. Keep no video history.
//! Submission times say nothing about when the monitor showed the image.
#![forbid(unsafe_code)]
use crate::render::output::Pixels;
use core::{
    ffi::CStr,
    fmt::{self, Write},
};

#[cfg(test)]
mod tests;

const HISTORY: usize = 96;
pub const MAX_JSON: usize = 32 * 1024;

#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub struct Sample {
    pub tick: u32,
    pub update: u32,
    pub clock: u32,
    pub delta: u32,
    pub gap_us: u32,
    pub update_draw_us: u32,
    pub draw_submit_us: u32,
    pub media_id: u32,
    pub media_origin: u32,
    pub media_flags: u32,
}

#[derive(Clone)]
struct History {
    samples: [Sample; HISTORY],
    next: usize,
    used: usize,
}
impl Default for History {
    fn default() -> Self {
        Self {
            samples: [Sample::default(); HISTORY],
            next: 0,
            used: 0,
        }
    }
}
impl History {
    fn push(&mut self, sample: Sample) {
        self.samples[self.next] = sample;
        self.next = (self.next + 1) % HISTORY;
        self.used = (self.used + 1).min(HISTORY);
    }
    fn ordered(&self) -> impl Iterator<Item = &Sample> {
        self.samples[self.next..]
            .iter()
            .chain(&self.samples[..self.next])
            .skip(HISTORY - self.used)
    }
}

// Input lengths come from the original version-2 report fields, with the
// last byte reserved for the terminator. Keep byte truncation before escaping.
fn field<const N: usize>(text: &[u8]) -> [u8; N] {
    let mut result = [0; N];
    let n = text.len().min(N - 1);
    result[..n].copy_from_slice(&text[..n]);
    result
}
fn value(bytes: &[u8]) -> &[u8] {
    CStr::from_bytes_until_nul(bytes).unwrap().to_bytes()
}

#[derive(Clone)]
pub struct Visit {
    pub id: u32,
    archive: [u8; 16],
    sha: [u8; 65],
}
impl Visit {
    pub fn new(id: u32, archive: &CStr, sha: &CStr) -> Self {
        Self {
            id,
            archive: field(archive.to_bytes()),
            sha: field(sha.to_bytes()),
        }
    }
}

#[derive(Debug, PartialEq, Eq)]
pub enum Request {
    None,
    Busy,
    Save(u32),
}

pub struct Live {
    pub visit: Visit,
    serial: u32,
    samples: History,
    pressed: bool,
    requested: bool,
    skipped: bool,
    status: Option<&'static CStr>,
}
impl Live {
    pub fn new(visit: Visit) -> Self {
        Self {
            visit,
            serial: 0,
            samples: History::default(),
            pressed: false,
            requested: false,
            skipped: false,
            status: None,
        }
    }

    pub fn key(&mut self, down: bool, playing: bool) -> bool {
        // A claimed key-up still belongs to the report after leaving Play.
        if !down {
            return core::mem::take(&mut self.pressed);
        }
        if !playing || self.visit.id == 0 {
            return false;
        }
        if !self.pressed {
            self.requested = true
        }
        self.pressed = true;
        true
    }

    pub fn cancel(&mut self) {
        self.pressed = false;
        self.requested = false;
    }

    pub fn submit(&mut self, sample: Sample, busy: bool) -> Request {
        self.samples.push(sample);
        if !core::mem::take(&mut self.requested) {
            return Request::None;
        }
        self.skipped = busy;
        if busy {
            return Request::Busy;
        }
        self.serial = self.serial.wrapping_add(1);
        Request::Save(self.serial)
    }

    pub fn snapshot(
        &self,
        engine: &CStr,
        recording: Option<&CStr>,
        appearance: u32,
        texture: i32,
    ) -> Snapshot {
        Snapshot {
            visit: self.visit.clone(),
            serial: self.serial,
            engine: field(engine.to_bytes()),
            recording: field(recording.unwrap_or_default().to_bytes()),
            appearance,
            texture,
            samples: self.samples.clone(),
        }
    }

    pub fn start_failed(&mut self) {
        self.status = Some(c"REPORT FAILED. CHECK LOG FOLDER AND VIDEO.");
    }
    pub fn completed(&mut self, saved: bool) {
        self.status = Some(if !saved {
            c"REPORT FAILED. CHECK DISK SPACE AND PERMISSIONS."
        } else if self.skipped {
            c"ONE SAVED. BUSY DURING NEXT REQUEST. TRY AGAIN."
        } else {
            c"REPORT SAVED IN OPENFCENGINE-LOGS."
        });
    }
    pub fn status(&self, busy: bool, sticks: bool, f9: bool) -> &'static CStr {
        if busy {
            return c"SAVING REPORT IN OPENFCENGINE-LOGS...";
        }
        self.status.unwrap_or(match (sticks, f9) {
            (true, true) => c"IN PLAY   F9 OR BOTH STICKS   SAVE FRAME REPORT",
            (false, true) => c"IN PLAY   F9   SAVE FRAME REPORT",
            (true, false) => c"IN PLAY   F8 OR BOTH STICKS   SAVE FRAME REPORT",
            (false, false) => c"IN PLAY   F8   SAVE FRAME REPORT",
        })
    }
}

pub struct Display {
    pub hd: i32,
    pub wide: i32,
    pub msaa: i32,
    pub window: Pixels,
    pub output: Pixels,
    device: [u8; 192],
}
impl Default for Display {
    fn default() -> Self {
        Self {
            hd: 0,
            wide: 0,
            msaa: 0,
            window: Pixels::default(),
            output: Pixels::default(),
            device: [0; 192],
        }
    }
}
impl Display {
    pub fn label(&mut self, source: &str) {
        self.device = field(source.as_bytes());
    }
}

struct Quoted<'a>(&'a [u8]);
impl fmt::Display for Quoted<'_> {
    fn fmt(&self, out: &mut fmt::Formatter<'_>) -> fmt::Result {
        out.write_char('"')?;
        for &c in value(self.0) {
            if matches!(c, b'\\' | b'"') {
                out.write_char('\\')?;
            }
            out.write_char(if (32..127).contains(&c) {
                char::from(c)
            } else {
                '?'
            })?;
        }
        out.write_char('"')
    }
}

/// A worker receives the whole snapshot by value. No reference into the
/// live mission, the renderer or the replay writer survives submission.
pub struct Snapshot {
    visit: Visit,
    serial: u32,
    samples: History,
    engine: [u8; 65],
    recording: [u8; 160],
    appearance: u32,
    texture: i32,
}

impl Snapshot {
    pub fn write(
        &self,
        out: &mut impl Write,
        frame: Pixels,
        d: &Display,
        sha: &CStr,
    ) -> fmt::Result {
        write!(
            out,
            r#"{{"version":2,"visit":{},"serial":{},"engine":{},"archive":{},"mission_sha256":{},"recording":{}"#,
            self.visit.id,
            self.serial,
            Quoted(&self.engine),
            Quoted(&self.visit.archive),
            Quoted(&self.visit.sha),
            Quoted(&self.recording)
        )?;
        write!(
            out,
            r#","frame_sha256":"{}","width":{},"height":{},"window":[{},{}],"output":[{},{}]"#,
            sha.to_str().map_err(|_| fmt::Error)?,
            frame.w,
            frame.h,
            d.window.w,
            d.window.h,
            d.output.w,
            d.output.h
        )?;
        writeln!(
            out,
            r#","appearance":{},"texture":{},"hd":{},"wide":{},"msaa":{},"device":{},"submissions":["#,
            self.appearance,
            self.texture,
            d.hd,
            d.wide,
            d.msaa,
            Quoted(&d.device)
        )?;
        for (i, s) in self.samples.ordered().enumerate() {
            if i > 0 {
                out.write_char(',')?;
            }
            write!(
                out,
                r#"{{"tick":{},"update":{},"clock":{},"delta":{},"gap_us":{}"#,
                s.tick, s.update, s.clock, s.delta, s.gap_us
            )?;
            write!(
                out,
                r#","update_draw_us":{},"draw_submit_us":{}"#,
                s.update_draw_us, s.draw_submit_us
            )?;
            writeln!(
                out,
                r#","media_id":{},"media_origin":{},"media_flags":{}}}"#,
                s.media_id, s.media_origin, s.media_flags
            )?;
        }
        out.write_str("]}\n")
    }
}
