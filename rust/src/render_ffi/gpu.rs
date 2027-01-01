//! SDL owns the device and the window. This backend owns two images,
//! an independent set of uploads for each camera, and one pending fence.
//! Only a completed game frame publishes a new image. Rewind and preview
//! draw into the other slot and cannot displace the displayed picture.
mod device;
mod memory;
#[cfg(feature = "module-tests")]
mod module_tests;
mod paint;
mod program;
pub(super) use program::Program;
mod sheets;

use super::{
    decoder::{self, Frame},
    presentation::backend::Backend,
};
use crate::{
    render::{
        camera::{Camera, Presentation, TEXTURES, Texture as Decoded, Vertex, View},
        decoder::{Scene, Stats},
        gpu::{BLENDS, Pass},
        output::{FrameResult, PresentResult},
    },
    sdl_ffi::{gpu::*, video::*},
};
use alloc::{boxed::Box, string::String};
use core::{
    ffi::{CStr, c_char},
    mem::size_of_val,
    ptr, slice,
};
use memory::{Command, Fence, Picture, Texture, Vertices};
use paint::Source;
use sheets::{Bank, Sheets};

#[derive(Default)]
struct Counts {
    frames: u32,
    msaa: u32,
    reads: u32,
    previews: u32,
    draws: u64,
    packets: u64,
    interleaved: u64,
}

#[derive(Default)]
struct Renderer {
    renderer: Handle,
    device: Handle,
    label: *const c_char,
    scene: *mut Scene,
    live: [*const Camera; 2],
    last: Option<Fence>,
    modes: device::Modes,
    pipelines: [[Handle; BLENDS]; 2],
    dummy: Texture,
    samples: Texture,
    sample_size: (i32, i32),
    pictures: [Picture; 2],
    published: usize,
    banks: [Bank; 2],
    sheets: Sheets,
    restore: bool,
    counts: Counts,
}

fn error() -> String {
    // SAFETY: copy the SDL-owned error before the next driver call.
    unsafe { CStr::from_ptr(SDL_GetError()) }
        .to_string_lossy()
        .into_owned()
}

impl Renderer {
    // Image IDs are one-based because zero signals failure. A preview
    // borrows the unpublished slot until the next draw reuses it.
    fn preview_image(&self) -> u32 {
        2 - self.published as u32
    }

    fn finish(&mut self) -> Option<()> {
        if let Some(fence) = self.last.take() {
            fence.wait()?
        }
        Some(())
    }
    fn invalidate(&mut self) {
        self.sheets.invalidate();
        for bank in &mut self.banks {
            for page in &mut bank.pages {
                page.revision = 0
            }
        }
    }
    fn reset(&mut self) {
        let _ = self.finish();
        if self.modes.playing {
            self.modes.playing = false;
            self.present_mode(VSYNC);
        }
        self.banks = Default::default();
        self.sheets = Sheets::default();
        self.live = [ptr::null(); 2];
        if !self.scene.is_null() {
            // SAFETY: this backend exclusively owns its decoded cameras.
            unsafe { decoder::hd_scene_reset(self.scene) }
        }
    }
    fn release_targets(&mut self) {
        self.pictures = Default::default();
        self.samples = Texture::default();
        self.sample_size = (0, 0);
    }
    fn blit(&self, dst: &FRect) -> bool {
        // SAFETY: the screen keeps its renderer until close. The HD
        // target is bottom-up, while SDL uses top-down window coordinates.
        unsafe {
            SDL_SetRenderDrawColor(self.renderer, 0, 0, 0, 255)
                && SDL_RenderClear(self.renderer)
                && SDL_RenderTextureRotated(
                    self.renderer,
                    self.pictures[self.published].wrapper,
                    ptr::null(),
                    dst,
                    0.,
                    ptr::null(),
                    2,
                )
        }
    }
}
impl Drop for Renderer {
    fn drop(&mut self) {
        let c = &self.counts;
        crate::log!(
            "scene GPU counters frames={} msaa={} previews={} reads={} draws={} packets={} interleaved={}",
            c.frames,
            c.msaa,
            c.previews,
            c.reads,
            c.draws,
            c.packets,
            c.interleaved
        );
        self.reset();
        self.present_mode(VSYNC);
        self.release_targets();
        // SAFETY: reset consumed all fences. Every created pipeline and
        // the decoder belong solely to this renderer until this point.
        unsafe {
            for pipeline in self.pipelines.into_iter().flatten() {
                if !pipeline.is_null() {
                    SDL_ReleaseGPUGraphicsPipeline(self.device, pipeline)
                }
            }
            decoder::hd_scene_destroy(self.scene);
        }
    }
}

// Backend call contract: the window serializes entry on the renderer
// thread. Each call receives the live object created by Program::open and
// independent frame/statistics storage. Close consumes the object once.
unsafe extern "C" fn close(state: Handle) {
    if !state.is_null() {
        // SAFETY: the factory allocated exactly one Renderer in this slot.
        unsafe { drop(Box::from_raw(state.cast::<Renderer>())) }
    }
}
unsafe extern "C" fn reset(state: Handle) {
    // SAFETY: no caller retains an active camera through reset.
    unsafe { (*state.cast::<Renderer>()).reset() }
}
unsafe extern "C" fn drop_targets(state: Handle) {
    // SAFETY: the display releases old targets only after reset.
    unsafe { (*state.cast::<Renderer>()).release_targets() }
}
unsafe extern "C" fn setup(state: Handle, active: bool) -> bool {
    // SAFETY: serialized setup on the active renderer.
    let r = unsafe { &mut *state.cast::<Renderer>() };
    if r.modes.playing || !r.modes.manage {
        return false;
    }
    r.present_mode(if active { r.modes.menu } else { VSYNC });
    active && r.modes.manage && r.modes.current == MAILBOX
}

unsafe extern "C" fn frame(state: Handle, frame: *const Frame, out: *mut Stats) -> FrameResult {
    // SAFETY: the decoder borrows all source spans through this call.
    // The returned cameras remain valid until the next decode or reset.
    let (r, frame, stats) = unsafe { (&mut *state.cast::<Renderer>(), &*frame, &mut *out) };
    r.live = [ptr::null(); 2];
    let result = unsafe { decoder::hd_scene_decode(r.scene, frame, stats) };
    if result != FrameResult::Complete {
        return result;
    }
    r.modes.playing = true;
    r.present_mode(r.modes.play);
    let main = unsafe { decoder::hd_scene_camera(r.scene, frame.view) };
    let left = unsafe { decoder::hd_scene_camera(r.scene, 1) };
    r.live = [main, left];
    let Some(main) = (unsafe { main.as_ref() }) else {
        return FrameResult::Failed;
    };
    if unsafe { r.draw(main, left.as_ref(), Source::Frame, stats) }.is_none() {
        let text = error();
        let reason = text.as_bytes();
        let prefix = b"GPU drawing: ";
        let count = reason.len().min(130);
        stats.reason.0[..prefix.len()].copy_from_slice(prefix);
        stats.reason.0[prefix.len()..prefix.len() + count].copy_from_slice(&reason[..count]);
        stats.reason.0[prefix.len() + count] = 0;
        return FrameResult::Failed;
    }
    r.published = 1 - r.published;
    r.counts.frames = r.counts.frames.wrapping_add(1);
    r.counts.msaa = r.counts.msaa.wrapping_add(stats.msaa);
    FrameResult::Complete
}
unsafe extern "C" fn image(state: Handle) -> u32 {
    // SAFETY: querying an image never borrows the texture itself.
    1 + unsafe { (*state.cast::<Renderer>()).published } as u32
}
unsafe extern "C" fn redraw(
    state: Handle,
    main: *const Camera,
    left: *const Camera,
    preview: *mut Stats,
) -> u32 {
    // SAFETY: the viewer or pause menu retains the supplied cameras
    // through this call. They never replace the decoder-owned live pair.
    let r = unsafe { &mut *state.cast::<Renderer>() };
    let mut local = Stats::default();
    let stats = unsafe { preview.as_mut() }.unwrap_or(&mut local);
    *stats = Stats::default();
    let Some(main) = (unsafe { main.as_ref() }) else {
        return 0;
    };
    let source = if preview.is_null() {
        Source::Rewind
    } else {
        Source::Comparison
    };
    // A redraw uploads a new vertex buffer. The next live preview must
    // restore the original, even if this redraw was refused.
    r.restore = true;
    let ok = unsafe { r.draw(main, left.as_ref(), source, stats) }.is_some();
    r.restore = true;
    if !ok {
        return 0;
    }
    if !preview.is_null() {
        r.counts.previews = r.counts.previews.wrapping_add(1)
    }
    r.preview_image()
}
unsafe extern "C" fn preview(state: Handle, look: i32, mode: i32, out: *mut Stats) -> u32 {
    // SAFETY: the decoder retains the completed pair until the next
    // submission. The optional right and left views share the same owner.
    let (r, stats) = unsafe { (&mut *state.cast::<Renderer>(), &mut *out) };
    *stats = Stats::default();
    let [main, left] = r.live;
    let Some(main) = (unsafe { main.as_ref() }) else {
        return 0;
    };
    if !(0..5).contains(&mode)
        || unsafe { r.draw(main, left.as_ref(), Source::Preview { look, mode }, stats) }.is_none()
    {
        return 0;
    }
    r.counts.previews = r.counts.previews.wrapping_add(1);
    r.preview_image()
}
unsafe extern "C" fn ribbon(state: Handle, surface: *const Surface, x: i32, bottom: i32) -> bool {
    // SAFETY: the UI retains the RGBA label through upload.
    unsafe {
        let r = &*state.cast::<Renderer>();
        r.pictures[r.published]
            .ribbon(r.device, &*surface, x, bottom)
            .is_some()
    }
}
unsafe extern "C" fn read(state: Handle, image: u32) -> *mut Surface {
    // SAFETY: the caller assumes ownership of each returned SDL surface.
    let r = unsafe { &mut *state.cast::<Renderer>() };
    if !(1..=2).contains(&image) {
        return ptr::null_mut();
    }
    if let Some(result) = r.pictures[(image - 1) as usize].read(r.device) {
        r.counts.reads = r.counts.reads.wrapping_add(1);
        result
    } else {
        ptr::null_mut()
    }
}

unsafe extern "C" fn present(state: Handle, area: *const Rect) -> PresentResult {
    // SAFETY: the screen lends one output rectangle while the window,
    // the renderer and both image slots are valid.
    unsafe {
        let r = &*state.cast::<Renderer>();
        let Rect { x, y, w, h } = *area;
        let dst = FRect {
            x: x as f32,
            y: y as f32,
            w: w as f32,
            h: h as f32,
        };
        PresentResult::sdl(
            r.blit(&dst),
            || SDL_RenderPresent(r.renderer),
            || SDL_GetWindowFlags(SDL_GetRenderWindow(r.renderer)) & (HIDDEN | MINIMIZED) != 0,
        )
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_gpu_blit(state: Handle, dst: *const FRect) -> bool {
    // SAFETY: the offscreen fixture inspects a completed frame before swap.
    unsafe { (*state.cast::<Renderer>()).blit(&*dst) }
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_gpu_backend"))]
pub(super) unsafe extern "C" fn backend(state: Handle) -> Backend {
    // SAFETY: startup passes a successfully initialized GPU scene.
    let r = unsafe { &*state.cast::<Renderer>() };
    Backend {
        state,
        name: r.label,
        device: r.name(),
        decoded: r.scene.cast(),
        setup: Some(setup),
        close: Some(close),
        reset: Some(reset),
        drop_targets: Some(drop_targets),
        prepare: Some(sheets::prepare),
        frame: Some(frame),
        image: Some(image),
        preview: Some(preview),
        redraw: Some(redraw),
        ribbon: Some(ribbon),
        present: Some(present),
        read: Some(read),
        ..Default::default()
    }
}
