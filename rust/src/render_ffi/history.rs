//! Copy only a complete presentation. The decoder owns the source arrays
//! through this synchronous call and reuses them as soon as it returns.
use super::camera::{array, borrow};
use crate::render::{
    camera::{Camera, Texture},
    history::{self, Capture, Frames, INDICES, Image, ORIGINAL_BYTES, Picture, SLOTS, View},
};
use alloc::alloc::{Layout, alloc, dealloc};
use core::{ffi::c_void, ptr};

unsafe fn image<'a>(t: &'a Texture) -> Option<Image<'a>> {
    if t.slot as usize >= SLOTS
        || t.revision == 0
        || !matches!(t.rows, 1 | 64)
        || !matches!(t.format, 3 | 7)
    {
        return None;
    }
    // SAFETY: decoded pages have an index plane and one or 64 ink rows.
    unsafe {
        Some(Image {
            info: *t,
            indices: array(t.indices, INDICES as u32)?,
            palette: array(t.palette, t.rows * 256)?,
        })
    }
}

unsafe fn view(camera: &Camera) -> Option<View<'_>> {
    // SAFETY: capture owns a complete decoder image for this call.
    let view = unsafe { borrow(camera)? };
    if view.draws.is_empty() || view.vertices.is_empty() {
        return None;
    }
    let mut images = history::reserve(view.textures.len())?;
    for texture in view.textures {
        // SAFETY: each texture belongs to this same submitted camera.
        images.push(unsafe { image(texture)? });
    }
    Some(View {
        info: *view.info,
        vertices: view.vertices,
        draws: view.draws,
        order: view.order,
        casters: view.casters,
        lamps: view.lamps,
        walls: view.walls.map_or(&[][..], core::slice::from_ref),
        images,
    })
}

unsafe fn capture(history: &mut Frames, p: &Picture) -> Option<()> {
    if let Some(ok) = history.repeat(p.point()) {
        return ok.then_some(());
    }
    if !p.classic.is_null() {
        if !p.main.is_null() || !p.left.is_null() {
            return None;
        }
        // SAFETY: the software canvas is always 640x480 RGB565, pitch 1280.
        let rgb = unsafe { array(p.classic, ORIGINAL_BYTES as u32)? };
        return history.push(p.point(), p.previous, Capture::Original(rgb));
    }
    // SAFETY: submitted HD descriptors stay alive for this push only.
    let main = unsafe { p.main.as_ref()? };
    let left = unsafe { p.left.as_ref() };
    let surface = main.presentation;
    if surface.view != if left.is_some() { 2 } else { 0 } {
        return None;
    }
    let first = unsafe { view(main)? };
    if let Some(left) = left {
        if left.presentation.view != 1
            || left.serial != main.serial
            || left.presentation.width != surface.width
            || left.presentation.height != surface.height
            || left.source_width != main.source_width
            || left.source_height != main.source_height
        {
            return None;
        }
        // SAFETY: complete left/right pair from the same presentation.
        let pair = [first, unsafe { view(left)? }];
        history.push(p.point(), p.previous, Capture::Hd(&pair))
    } else {
        history.push(p.point(), p.previous, Capture::Hd(&[first]))
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_replay_frames_create(limit: usize) -> *mut c_void {
    let Some(history) = Frames::new(limit) else {
        return ptr::null_mut();
    };
    // SAFETY: allocation matches destroy exactly. A missing cache disables
    // picture inspection without failing replay playback.
    unsafe {
        let p = alloc(Layout::new::<Frames>()).cast::<Frames>();
        if !p.is_null() {
            p.write(history);
        }
        p.cast()
    }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_replay_frames_destroy(cache: *mut c_void) {
    if cache.is_null() {
        return;
    }
    // SAFETY: the viewer consumes the opaque handle once when abandoning
    // a camera or closing playback. No picture survives its cache.
    unsafe {
        ptr::drop_in_place(cache.cast::<Frames>());
        dealloc(cache.cast(), Layout::new::<Frames>());
    }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_replay_frames_push(
    cache: *mut c_void,
    p: *const Picture,
) -> i32 {
    // SAFETY: a single writer submits the decoder's current non-overlapping
    // picture while the cache is inaccessible to the review panel.
    unsafe {
        let (Some(history), Some(p)) = (cache.cast::<Frames>().as_mut(), p.as_ref()) else {
            return 0;
        };
        capture(history, p).is_some().into()
    }
}

#[cfg(feature = "module-tests")]
mod fixture {
    use super::*;
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_replay_frames_bytes(cache: *const c_void) -> usize {
        // SAFETY: caller owns this cache until the next viewer step.
        unsafe { cache.cast::<Frames>().as_ref() }.map_or(0, Frames::bytes)
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_replay_frames_find(cache: *const c_void, tick: u32) -> *const Picture {
        // SAFETY: caller holds the returned view until the next viewer step.
        unsafe { cache.cast::<Frames>().as_ref() }
            .and_then(|h| h.find(tick))
            .map_or(ptr::null(), ptr::from_ref)
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_replay_frames_next(cache: *const c_void, tick: u32) -> *const Picture {
        // SAFETY: same ownership as find.
        unsafe { cache.cast::<Frames>().as_ref() }
            .and_then(|h| h.next(tick))
            .map_or(ptr::null(), ptr::from_ref)
    }
}
