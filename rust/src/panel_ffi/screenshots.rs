//! Reserve the whole pair before encoding. One failed capture removes
//! just the files created in that attempt, including a partial PNG.
use crate::{
    dialogs::screenshots::{DIRECTORY, DateTime, Label, Name},
    sdl_ffi::video::Surface,
};
use core::{
    ffi::{CStr, c_char},
    mem::MaybeUninit,
    ptr,
    sync::atomic::{AtomicU32, Ordering},
};

// The host keeps the original Windows path for rollback. On POSIX a
// directory descriptor pins the parent throughout both encodes.
#[repr(C)]
struct File {
    #[cfg(windows)]
    handle: *mut core::ffi::c_void,
    #[cfg(windows)]
    path: [u16; super::super::output_path::CAPACITY],
    #[cfg(not(windows))]
    descriptor: i32,
}
unsafe extern "C" {
    fn SDL_GetCurrentTime(time: *mut i64) -> bool;
    fn SDL_TimeToDateTime(time: i64, date: *mut DateTime, local: bool) -> bool;
    fn fc_shot_directory(folder: *const c_char, pid: *mut u32) -> i32;
    fn fc_shot_create(directory: i32, name: *const c_char, file: *mut File) -> i32;
    fn fc_shot_finish(file: *mut File, surface: *mut Surface) -> i32;
    fn fc_shot_remove(directory: i32, name: *const c_char, file: *const File) -> i32;
    #[cfg(not(windows))]
    fn close(fd: i32) -> i32;
}

struct Directory(i32);
#[cfg(not(windows))]
impl Drop for Directory {
    fn drop(&mut self) {
        // SAFETY: this is the only owner of the pinned directory.
        unsafe {
            close(self.0);
        }
    }
}

struct Pending {
    name: Name,
    file: File,
}
enum Failure {
    Collision,
    Create,
    Encode,
    Close,
}
impl Failure {
    fn phase(&self) -> &'static str {
        match self {
            Self::Collision | Self::Create => "create",
            Self::Encode => "encode",
            Self::Close => "close",
        }
    }
}
impl Directory {
    fn create(&self, name: Name) -> Result<Pending, Failure> {
        let mut file = MaybeUninit::zeroed();
        // SAFETY: name is terminated. Success initializes the output and
        // transfers one exclusive handle, consumed exactly once by finish.
        match unsafe { fc_shot_create(self.0, name.native().as_ptr(), file.as_mut_ptr()) } {
            1 => Ok(Pending {
                name,
                file: unsafe { file.assume_init() },
            }),
            0 => Err(Failure::Collision),
            _ => Err(Failure::Create),
        }
    }
    fn remove(&self, shot: &Pending) {
        // SAFETY: removal only reads the path of a file we just closed.
        if unsafe { fc_shot_remove(self.0, shot.name.native().as_ptr(), &shot.file) } == 0 {
            crate::log!("screenshot cleanup failed file={}", shot.name.relative());
        }
    }
}

#[derive(Clone, Copy)]
struct Frame<'a> {
    surface: *mut Surface,
    label: Label<'a>,
}
impl<'a> Frame<'a> {
    fn checked((surface, label): (*mut Surface, &'a CStr)) -> Option<Self> {
        if surface.is_null() {
            return None;
        }
        Some(Self {
            surface,
            label: Label::checked(label)?,
        })
    }
}

fn capture(frames: &[Frame<'_>]) -> Result<(), &'static str> {
    static SERIAL: AtomicU32 = AtomicU32::new(0);
    let mut now = 0;
    let mut time = DateTime::default();
    // SAFETY: SDL fills both local outputs synchronously. UTC matches
    // the filenames produced across different host time zones.
    if !unsafe { SDL_GetCurrentTime(&mut now) && SDL_TimeToDateTime(now, &mut time, false) } {
        return Err("clock");
    }
    let mut pid = 0;
    // SAFETY: a static directory name and a writable process ID.
    let directory = unsafe { fc_shot_directory(DIRECTORY.as_ptr(), &mut pid) };
    if directory < 0 {
        return Err("directory");
    }
    let directory = Directory(directory);
    for _ in 0..16 {
        let id = SERIAL.fetch_add(1, Ordering::Relaxed).wrapping_add(1);
        let mut pending = [None, None];
        let mut failure = None;
        for (i, frame) in frames.iter().enumerate() {
            let first = (i == 1).then_some(frames[0].label);
            let name = Name::new(&time, pid, id, frame.label, first);
            match name
                .ok_or(Failure::Create)
                .and_then(|name| directory.create(name))
            {
                Ok(shot) => pending[i] = Some(shot),
                Err(why) => {
                    failure = Some(why);
                    break;
                }
            }
        }
        for (shot, frame) in pending.iter_mut().flatten().zip(frames) {
            // A null surface closes without encoding after any failure.
            let surface = if failure.is_none() {
                frame.surface
            } else {
                ptr::null_mut()
            };
            // SAFETY: each handle is exclusive and open. The caller lends
            // the complete image for this synchronous write.
            match unsafe { fc_shot_finish(&mut shot.file, surface) } {
                1 => continue,
                0 => failure.get_or_insert(Failure::Close),
                _ => failure.get_or_insert(Failure::Encode),
            };
        }
        if let Some(why) = failure {
            for shot in pending.iter().flatten() {
                directory.remove(shot);
            }
            if matches!(why, Failure::Collision) {
                continue;
            }
            return Err(why.phase());
        }
        for (shot, frame) in pending.iter().flatten().zip(frames) {
            // SAFETY: saving borrows each surface through this report.
            let (width, height) = unsafe { ((*frame.surface).w, (*frame.surface).h) };
            crate::log!(
                "screenshot file={} width={} height={}",
                shot.name.relative(),
                width,
                height
            );
        }
        return Ok(());
    }
    Err("create")
}

/// Each non-null surface must be valid on the UI thread through this call.
pub(super) unsafe fn save(
    primary: (*mut Surface, &CStr),
    other: Option<(*mut Surface, &CStr)>,
) -> bool {
    let Some(first) = Frame::checked(primary) else {
        return false;
    };
    let mut frames = [first; 2];
    let count = if let Some(other) = other {
        let Some(second) = Frame::checked(other) else {
            return false;
        };
        frames[1] = second;
        2
    } else {
        1
    };
    if let Err(phase) = capture(&frames[..count]) {
        crate::log!(
            "screenshot failed directory={} phase={}",
            DIRECTORY.to_str().unwrap(),
            phase
        );
        return false;
    }
    true
}
