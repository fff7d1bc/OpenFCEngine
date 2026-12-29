//! Only a worker's private copies cross this boundary. Native path formation,
//! directory creation and no-overwrite publication stay with the host.
use crate::{
    render::output::Pixels,
    report::{Display, Snapshot},
    sdl_ffi::video::{SDL_ConvertSurface, SDL_DestroySurface, Surface},
    stdio::Text,
};
use core::{
    ffi::{CStr, c_char},
    fmt::Write,
    ptr::NonNull,
};

// MAX_PATH on Windows or PATH_MAX on the supported Unix desktops.
const CAP: usize = if cfg!(windows) {
    260
} else if cfg!(target_os = "macos") {
    1024
} else {
    4096
};
const RGB24: u32 = 0x17101803;
const VERTICAL: i32 = 2;

unsafe extern "C" {
    fn SDL_FlipSurface(image: *mut Surface, flip: i32) -> bool;
    fn fc_report_folder(dir: *const c_char, probe: i32) -> i32;
    fn fc_report_bitmap(dir: *const c_char, probe: i32, rgb: *mut Surface, sha: *mut u8) -> i32;
    fn fc_report_publish(dir: *const c_char, probe: i32, bytes: *const u8, len: usize) -> i32;
    fn fc_write_log(line: *const u8, len: usize);
}

#[derive(Clone)]
pub(super) struct Target {
    dir: [u8; CAP],
    probe: i32,
}
impl Target {
    pub fn new(logs: &CStr, probe: bool, id: u32, serial: u32) -> Option<Self> {
        let mut dir = [0; CAP];
        let base = logs.to_bytes();
        dir.get_mut(..base.len())?.copy_from_slice(base);
        write!(Text(&mut dir[base.len()..]), "/report-{id}-{serial}").ok()?;
        Some(Self {
            dir,
            probe: probe.into(),
        })
    }

    pub fn log(self, id: u32, serial: u32, tick: u32, saved: bool) {
        // A lab path can contain native bytes or exceed the normal log
        // line length. Write the original spelling, including the newline.
        let mut bytes = [0; CAP + 128];
        let mut text = Text(&mut bytes);
        write!(
            text,
            "live-report id={id} serial={serial} tick={tick} saved={} folder=",
            i32::from(saved)
        )
        .unwrap();
        let dir = CStr::from_bytes_until_nul(&self.dir).unwrap().to_bytes();
        text.0[..dir.len()].copy_from_slice(dir);
        text.0[dir.len()] = b'\n';
        let used = CAP + 128 - text.0.len() + dir.len() + 1;
        // SAFETY: the host synchronously consumes these initialized bytes.
        unsafe { fc_write_log(bytes.as_ptr(), used) };
    }
}

pub(super) struct Frame(NonNull<Surface>);
// SAFETY: a frame is a stand-alone SDL software surface with no other
// owners. Only the worker accesses its pixels after the handoff.
unsafe impl Send for Frame {}
impl Frame {
    /// Take sole ownership of a surface returned by the renderer's readback.
    pub unsafe fn take(image: *mut Surface) -> Option<Self> {
        NonNull::new(image).map(Self)
    }
}
impl Drop for Frame {
    fn drop(&mut self) {
        // SAFETY: the one owning Frame is going out of scope.
        unsafe { SDL_DestroySurface(self.0.as_ptr()) };
    }
}

pub(super) struct Job {
    pub target: Target,
    pub snapshot: Snapshot,
    pub display: Display,
    pub picture: Frame,
}
impl Job {
    pub fn save(self) -> bool {
        let dir = self.target.dir.as_ptr().cast();
        let probe = self.target.probe;
        // SAFETY: the terminated directory stays live throughout each
        // synchronous native call. No other thread accesses either surface.
        if unsafe { fc_report_folder(dir, probe) } == 0 {
            return false;
        }
        let mut sha = [0; 65];
        let frame = unsafe {
            let surface = self.picture.0.as_ptr();
            let Some(rgb) = Frame::take(SDL_ConvertSurface(surface, RGB24)) else {
                return false;
            };
            // Renderer readback and Classic software frames have opposite row orders.
            if self.display.hd != 0 && !SDL_FlipSurface(rgb.0.as_ptr(), VERTICAL) {
                return false;
            }
            if fc_report_bitmap(dir, probe, rgb.0.as_ptr(), sha.as_mut_ptr()) == 0 {
                return false;
            }
            Pixels {
                w: (*surface).w,
                h: (*surface).h,
            }
        };
        let Ok(digest) = CStr::from_bytes_until_nul(&sha) else {
            return false;
        };
        // The largest version-2 report fits in 32 KiB. Never publish a
        // partial row, including when a future field outgrows this limit.
        let mut bytes = [0; crate::report::MAX_JSON];
        let mut text = Text(&mut bytes);
        if self
            .snapshot
            .write(&mut text, frame, &self.display, digest)
            .is_err()
        {
            return false;
        }
        let used = crate::report::MAX_JSON - text.0.len();
        // SAFETY: the staging write consumes only the formatted prefix.
        unsafe { fc_report_publish(dir, probe, bytes.as_ptr(), used) != 0 }
    }
}
