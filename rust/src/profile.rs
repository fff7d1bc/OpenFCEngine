//! One set of progress slots for both modes. Settings have separate files,
//! but a single press of Save publishes them as one recoverable change.
#![forbid(unsafe_code)]
pub mod progress;
pub mod record;
pub mod settings;
use core::ffi::CStr;
use progress::{Progress, Slot};
use record::{Kind, Record};
use settings::{Camera, Pad, Value};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(i32)]
pub enum Error {
    Empty = 1,
    Corrupt,
    Unsupported,
    Io,
    Invalid,
    Exists,
    Partial,
}
pub type Result<T = ()> = core::result::Result<T, Error>;

pub fn description(code: i32) -> &'static CStr {
    match code {
        0 => c"OK",
        1 => c"Empty slot / no saved preferences",
        2 => c"Corrupt or truncated profile file",
        3 => c"Unsupported profile format or progress values",
        4 => c"Profile I/O failed",
        5 => c"Invalid argument or unsafe profile path",
        6 => c"Slot already exists; confirm overwrite",
        7 => c"Could not restore all previous preferences",
        _ => c"Unknown profile status",
    }
}

pub struct WriteError {
    pub kind: Error,
    // A flush of the directory may fail after atomic replacement.
    pub published: bool,
}

/// A batch can fail before it reaches a file. Once a destination is
/// known, retain it even if rolling back an earlier write also fails.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct PreferenceError {
    pub file: Option<Kind>,
    pub reason: Error,
}

impl From<Error> for PreferenceError {
    fn from(reason: Error) -> Self {
        Self { file: None, reason }
    }
}

pub type PreferenceResult<T = ()> = core::result::Result<T, PreferenceError>;

pub trait Files {
    fn now(&self) -> u64;
    fn read(&self, name: &CStr) -> Result<Record>;
    fn write(
        &self,
        name: &CStr,
        record: &Record,
        overwrite: bool,
    ) -> core::result::Result<(), WriteError>;
    fn remove(&self, name: &CStr);
}

pub fn load(files: &impl Files, slot: Slot) -> Result<(Progress, u64)> {
    let name = slot.file();
    let record = files.read(CStr::from_bytes_with_nul(&name).unwrap())?;
    let (time, payload) = record.decode(Kind::Progress, slot.number())?;
    let progress = payload.try_into().map_err(|_| Error::Corrupt)?;
    progress::supported(&progress)
        .then_some((progress, time))
        .ok_or(Error::Unsupported)
}

pub fn save(files: &impl Files, slot: Slot, progress: &Progress, overwrite: bool) -> Result {
    if !progress::supported(progress) {
        return Err(Error::Unsupported);
    }
    let name = slot.file();
    let record = Record::encode(Kind::Progress, slot.number(), files.now(), progress);
    files
        .write(
            CStr::from_bytes_with_nul(&name).unwrap(),
            &record,
            overwrite,
        )
        .map_err(|err| err.kind)
}

pub fn read(files: &impl Files, kind: Kind) -> Result<Value> {
    Value::decode(kind, &files.read(kind.path())?)
}

pub fn write(files: &impl Files, value: Value) -> Result {
    let payload = value.encode()?;
    files
        .write(payload.kind.path(), &payload.record(files.now()), true)
        .map_err(|err| err.kind)
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Preferences {
    pub(crate) save_scene: i32,
    pub(crate) height: i32,
    pub(crate) aspect: i32,
    pub(crate) save_recording: i32,
    pub(crate) record: i32,
    pub(crate) save_audio: i32,
    pub(crate) effects: i32,
    pub(crate) music: i32,
    pub(crate) save_controller: i32,
    pub(crate) direct: i32,
    pub(crate) layout: Pad,
    pub(crate) save_presentation: i32,
    pub(crate) look: i32,
    pub(crate) pad: i32,
    pub(crate) save_display: i32,
    pub(crate) mode: i32,
    pub(crate) scale: i32,
    pub(crate) bars: i32,
    pub(crate) save_upscaling: i32,
    pub(crate) texture: i32,
    pub(crate) save_details: i32,
    pub(crate) details: i32,
    pub(crate) save_mix: i32,
    pub(crate) speech: i32,
    pub(crate) limiter: i32,
    pub(crate) save_visuals: i32,
    pub(crate) visuals: i32,
    pub(crate) save_camera: i32,
    pub(crate) camera: [Camera; 2],
}

impl Preferences {
    pub fn retry(&mut self, failed: u32) {
        let flags = [
            (Kind::Scene, &mut self.save_scene),
            (Kind::Recording, &mut self.save_recording),
            (Kind::Audio, &mut self.save_audio),
            (Kind::Controller, &mut self.save_controller),
            (Kind::Presentation, &mut self.save_presentation),
            (Kind::Upscaling, &mut self.save_upscaling),
            (Kind::Details, &mut self.save_details),
            (Kind::Mix, &mut self.save_mix),
            (Kind::Visuals, &mut self.save_visuals),
            (Kind::Camera, &mut self.save_camera),
            (Kind::Display, &mut self.save_display),
        ];
        for (kind, flag) in flags {
            if failed & kind.bit() != 0 {
                *flag = 1
            }
        }
    }

    /// Keep publication order stable. The display is applied last, after
    /// the records needed when opening or restoring the window.
    pub fn apply(&self, files: &impl Files, failed: &mut u32) -> PreferenceResult {
        use Value::*;
        let changes = [
            (self.save_scene, Scene(self.height, self.aspect)),
            (self.save_recording, Recording(self.record)),
            (self.save_audio, Audio(self.effects, self.music)),
            (self.save_controller, Controller(self.direct, self.layout)),
            (self.save_presentation, Presentation(self.look, self.pad)),
            (self.save_upscaling, Upscaling(self.texture)),
            (self.save_details, Details(self.details)),
            (self.save_mix, Mix(self.speech, self.limiter)),
            (self.save_visuals, Visuals(self.visuals)),
            (self.save_camera, Camera(self.camera)),
            (self.save_display, Display(self.mode, self.scale, self.bars)),
        ];
        publish(files, failed, changes)
    }
}

#[derive(Clone, Copy)]
struct Change {
    kind: Kind,
    before: Option<Record>,
    after: Record,
}
fn existing(files: &impl Files, kind: Kind) -> Result<Option<Record>> {
    match files.read(kind.path()) {
        Ok(r) => Ok(Some(r)),
        Err(Error::Empty) => Ok(None),
        Err(e) => Err(e),
    }
}

impl Change {
    fn stage(files: &impl Files, value: Value) -> PreferenceResult<Self> {
        let payload = value.encode()?;
        let kind = payload.kind;
        let after = payload.record(files.now());
        Ok(Self {
            kind,
            before: existing(files, kind).map_err(|reason| PreferenceError {
                file: Some(kind),
                reason,
            })?,
            after,
        })
    }
    fn restore(&self, files: &impl Files) -> bool {
        let mut current = existing(files, self.kind);
        // Never undo a concurrent writer. An error after a successful
        // replacement still counts as a restore if the readback matches.
        if current == Ok(Some(self.after)) {
            if let Some(old) = self.before {
                let _ = files.write(self.kind.path(), &old, true);
            } else {
                files.remove(self.kind.path());
            }
            current = existing(files, self.kind);
        }
        current == Ok(self.before)
    }
}

fn publish<const N: usize>(
    files: &impl Files,
    failed: &mut u32,
    changes: [(i32, Value); N],
) -> PreferenceResult {
    let mut pending = [None; N];
    let mut count = 0;
    for (enabled, value) in changes {
        if enabled == 0 {
            continue;
        }
        pending[count] = Some(Change::stage(files, value)?);
        count += 1;
    }
    let mut completed = 0;
    for (index, file) in pending.iter().flatten().enumerate() {
        if let Err(failure) = files.write(file.kind.path(), &file.after, file.before.is_some()) {
            let mut reason = failure.kind;
            let undo = index + usize::from(failure.published);
            for prior in pending[..undo].iter().rev().flatten() {
                if !prior.restore(files) {
                    *failed |= prior.kind.bit();
                    reason = Error::Partial;
                }
            }
            return Err(PreferenceError {
                file: Some(file.kind),
                reason,
            });
        }
        completed |= file.kind.bit();
    }
    *failed &= !completed;
    Ok(())
}

#[cfg(test)]
mod tests;
