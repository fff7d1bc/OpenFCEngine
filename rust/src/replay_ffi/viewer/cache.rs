//! A missing picture or a changed texture generation breaks the rewind
//! interval. Keep only a contiguous run of complete, independently owned
//! views. Classic copies the surface. HD keeps the decoded cameras and
//! defers rendering until a frame is requested.
use super::{CachedPicture, presentation};
use crate::{
    console::report,
    pause_ffi::{fc_panel_classic_frame, fc_panel_pause_image},
    render_ffi::history::{
        fc_replay_frames_create, fc_replay_frames_destroy, fc_replay_frames_push,
    },
    sdl_ffi::video::SDL_DestroySurface,
};
use core::{ffi::c_void, ptr};

#[cfg(not(feature = "module-tests"))]
use crate::render_ffi::presentation::pixels::{fc_scene_cameras, fc_scene_redraw};
#[cfg(feature = "module-tests")]
use crate::{render::camera::Camera, sdl_ffi::video::Surface};
#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_scene_cameras(tick: u32, left: *mut *const Camera, generation: *mut u32)
    -> *const Camera;
    fn fc_scene_redraw(main: *const Camera, left: *const Camera) -> *mut Surface;
}

const LIMIT: usize = 128 * 1024 * 1024;
#[cfg_attr(feature = "module-tests", repr(C))]
pub(super) struct Cache {
    frames: *mut c_void,
    generation: u32,
    pub enabled: i32,
    hd: i32,
}

// SAFETY: this handle owns the heap allocation, including the buffers to
// which the saved camera pointers refer. No borrowed decoder or SDL
// resources are retained. The screen thread alone accesses the cache.
#[cfg(not(feature = "module-tests"))]
unsafe impl Send for Cache {}

impl Cache {
    pub(super) const fn new() -> Self {
        Self {
            frames: ptr::null_mut(),
            generation: 0,
            enabled: 0,
            hd: 0,
        }
    }
    pub fn frames(&self) -> Option<&super::Frames> {
        // SAFETY: only this cache owns the allocation. A picture may be
        // borrowed until the next exclusive update or discard.
        unsafe { self.frames.cast::<super::Frames>().as_ref() }
    }

    pub fn discard(&mut self) {
        // SAFETY: this is the viewer's sole owner. The review menu has
        // returned all borrowed pictures before pushing or discarding.
        unsafe { fc_replay_frames_destroy(core::mem::replace(&mut self.frames, ptr::null_mut())) };
    }

    pub unsafe fn remember(&mut self, tick: u32, previous: u32, elapsed: u64, pixels: *const u8) {
        if self.enabled == 0 {
            return;
        }
        let mut generation = 0;
        let hd = presentation::active();
        let mut picture = CachedPicture {
            tick,
            previous,
            elapsed,
            main: ptr::null(),
            left: ptr::null(),
            classic: ptr::null(),
        };
        if hd {
            // SAFETY: unlock has completed both cameras. The scene
            // retains them until the next decode on the current thread.
            picture.main = unsafe { fc_scene_cameras(tick, &mut picture.left, &mut generation) };
        } else {
            picture.classic = pixels;
        }
        if picture.main.is_null() && picture.classic.is_null() {
            self.discard();
            return;
        }
        if self.generation != generation || self.hd != i32::from(hd) {
            self.discard();
        }
        self.generation = generation;
        self.hd = hd.into();
        if self.frames.is_null() {
            self.frames = fc_replay_frames_create(LIMIT)
        }
        // SAFETY: the decoder or locked original surface supplies all data
        // through this copy. No borrowed pointers survive the push.
        if unsafe { fc_replay_frames_push(self.frames, &picture) } == 0 {
            self.discard();
            self.enabled = 0;
            report(format_args!(
                "viewer recent pictures unavailable tick={tick}"
            ));
        }
    }
}

pub(super) unsafe fn show(p: &CachedPicture) -> bool {
    // SAFETY: selected picture is pinned through the redraw. Both paths
    // return one owned surface. Only the classic pixels remain borrowed.
    unsafe {
        let frame = if p.classic.is_null() {
            fc_scene_redraw(p.main, p.left)
        } else {
            fc_panel_classic_frame(p.classic)
        };
        if frame.is_null() {
            return false;
        }
        let shown = fc_panel_pause_image(frame, (!p.main.is_null()).into());
        SDL_DestroySurface(frame);
        shown != 0
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_review_show(p: &CachedPicture) -> i32 {
    // SAFETY: the desktop fixture retains its history until return.
    i32::from(unsafe { show(p) })
}
