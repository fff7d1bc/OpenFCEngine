//! Pause, replay comparison and explicit reports use copies of a complete
//! picture. A display ID never extends the lifetime of a renderer image.
use super::*;
use crate::{
    dialogs::picture::Picture,
    profile::settings::AA,
    render::{
        classic::{brightness, midtone},
        decoder::{Camera, Vertex},
        presentation::Pause,
    },
    render_ffi::decoder,
    report::Display,
};
use alloc::vec::Vec;

const WIDTH: usize = 640;
const HEIGHT: usize = 480;
const PIXELS: usize = WIDTH * HEIGHT;
static ORIGINAL: State<[u16; PIXELS]> = State::new([0; PIXELS]);

unsafe extern "C" {
    fn SDL_FlipSurface(surface: *mut Surface, flip: i32) -> bool;
}

pub(crate) unsafe fn report_pixels(
    report: &mut Display,
    pixels: *const u8,
    pitch: i32,
) -> *mut Surface {
    window::measure(state().window);
    let s = state();
    report.window = s.screen.window;
    if s.timeline.active(s.output.attached())
        && let Some(image) = s.timeline.image
    {
        let Some(_context) = s.output.enter(s.owner) else {
            return ptr::null_mut();
        };
        report.hd = 1;
        report.wide = image.wide.into();
        report.msaa = image.msaa as i32;
        report.output = s.screen.drawable;
        let mut name = unsafe { text(s.output.name) };
        let device = if s.output.device.is_null() {
            "unknown".into()
        } else {
            unsafe { text(s.output.device) }
        };
        name.push_str(" / ");
        name.push_str(&device);
        report.label(&name);
        return s.output.read(s.output.current_image());
    }
    report.output = s.screen.renderer;
    report.label("Software RGB565");
    if pixels.is_null() || pitch < 2 * WIDTH as i32 {
        return ptr::null_mut();
    }
    unsafe {
        let surface = SDL_CreateSurface(WIDTH as i32, HEIGHT as i32, RGB565);
        if let Some(copy) = surface.as_ref() {
            for row in 0..HEIGHT {
                ptr::copy_nonoverlapping(
                    pixels.add(row * pitch as usize),
                    copy.pixels.cast::<u8>().add(row * copy.pitch as usize),
                    WIDTH * 2,
                );
            }
        }
        surface
    }
}

pub(crate) unsafe fn compare_hold(pixels: *const u8, serial: u32) {
    if !update(|s| s.timeline.comparison.hold(serial, !pixels.is_null())) {
        return;
    }
    // SAFETY: unlock passes a packed 640 by 480 RGB565 frame for this
    // serial. Copy it now, before the pause menu can clear the primary.
    ORIGINAL
        .try_with(|out| unsafe {
            ptr::copy_nonoverlapping(pixels, out.as_mut_ptr().cast(), PIXELS * 2)
        })
        .expect("overlapping comparison frames")
}

fn original(look: i32) -> *mut Surface {
    let level = brightness(look);
    // SAFETY: a newly-created RGB565 surface has aligned rows of at
    // least WIDTH pixels and no other owner until this call returns.
    unsafe {
        let surface = SDL_CreateSurface(WIDTH as i32, HEIGHT as i32, RGB565);
        if let Some(copy) = surface.as_ref() {
            ORIGINAL
                .try_with(|pixels| {
                    for (y, input) in pixels.as_chunks::<WIDTH>().0.iter().enumerate() {
                        let row = copy
                            .pixels
                            .cast::<u8>()
                            .add(y * copy.pitch as usize)
                            .cast::<u16>();
                        let target = core::slice::from_raw_parts_mut(row, WIDTH);
                        if level == 0 {
                            target.copy_from_slice(input)
                        } else {
                            for (to, &from) in target.iter_mut().zip(input) {
                                *to = midtone(from, level)
                            }
                        }
                    }
                })
                .expect("concurrent pause picture");
        }
        surface
    }
}

fn cameras(output: Backend) -> (*const Camera, *const Camera) {
    // SAFETY: the backend preserves a decoded pair until the next draw,
    // reset or close. Callers consume these views within that interval.
    unsafe {
        let left = decoder::hd_scene_camera(output.decoded.cast(), 1);
        let main =
            decoder::hd_scene_camera(output.decoded.cast(), if left.is_null() { 0 } else { 2 });
        (main, left)
    }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_scene_cameras(
    tick: u32,
    left: *mut *const Camera,
    generation: *mut u32,
) -> *const Camera {
    let s = state();
    if !s.timeline.replayable(tick) || s.output.decoded.is_null() {
        return ptr::null();
    }
    let (main, first) = cameras(s.output);
    // SAFETY: the viewer provides two writable outputs.
    unsafe {
        generation.write(s.timeline.generation);
        left.write(first)
    }
    main
}

fn size(camera: &Camera) -> Pixels {
    Pixels {
        w: camera.presentation.width,
        h: camera.presentation.height,
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_scene_redraw(
    main: *const Camera,
    left: *const Camera,
) -> *mut Surface {
    let s = state();
    let Some(redraw) = s.output.redraw else {
        return ptr::null_mut();
    };
    // SAFETY: the viewer retains both camera snapshots through the call.
    if s.timeline.image.is_none()
        || unsafe { main.as_ref() }.is_none_or(|m| size(m) != s.timeline.target)
    {
        return ptr::null_mut();
    }
    let Some(_context) = s.output.enter(s.owner) else {
        return ptr::null_mut();
    };
    s.output
        .read(unsafe { redraw(s.output.state, main, left, ptr::null_mut()) })
}

pub(crate) fn pause_frame() -> *mut Surface {
    let s = state();
    let t = s.timeline;
    let Some(pick) = t.pause(s.output.attached(), !s.output.decoded.is_null()) else {
        return ptr::null_mut();
    };
    if pick == Pause::Original {
        return original(appearance());
    }
    let Some(current) = s.output.enter(s.owner) else {
        return ptr::null_mut();
    };
    let image = match pick {
        Pause::Displayed(image) => image,
        _ => s.output.current_image(),
    };
    let surface = s.output.read(image);
    drop(current);
    if !surface.is_null() {
        crate::log!(
            "pause backdrop displayed={} submitted={} size={}x{}",
            t.displayed,
            t.counts.submitted,
            t.target.w,
            t.target.h
        );
        if t.viewer_tick != 0 {
            crate::log!(
                "viewer image tick={} submitted={} displayed={} omitted={}",
                t.viewer_tick,
                t.counts.submitted,
                t.displayed,
                t.omitted
            );
        }
    }
    surface
}

pub(crate) fn compare_start() -> Option<(i32, i32)> {
    let t = state().timeline;
    if !compare_ready(t.viewer_tick) {
        return None;
    }
    let ids = t.target.ids(t.expanded);
    crate::log!(
        "appearance freeze submitted={} displayed={} ready={} tick={} serial={}",
        t.counts.submitted,
        t.displayed,
        t.image.is_some() as i32,
        t.comparison.tick,
        t.comparison.serial
    );
    Some(ids)
}

fn compare(s: Session, pic: &Picture, stats: &mut Stats) -> Option<u32> {
    let (main, left) = cameras(s.output);
    let serial = s.timeline.comparison.serial;
    // SAFETY: the active context owns the decoder and both original
    // cameras. A preview uses separate output descriptors and, on resize,
    // disjoint vertex ranges. The backend consumes them before returning.
    unsafe {
        let main = main.as_ref()?;
        let left = left.as_ref();
        if main.serial != serial || left.is_some_and(|c| c.serial != serial) {
            return None;
        }
        let target = mode::target(pic.height, pic.aspect);
        let mut scratch = Vec::<Vertex>::new();
        let mut a = Camera::default();
        let mut b = Camera::default();
        let resized = size(main) != target || left.is_some_and(|c| size(c) != target);
        let offset = main.vertex_count as usize;
        let buffer = if resized {
            let count = offset.checked_add(left.map_or(0, |c| c.vertex_count as usize))?;
            scratch.try_reserve_exact(count.max(1)).ok()?;
            scratch.resize(count.max(1), Vertex::default());
            scratch.as_mut_ptr()
        } else {
            ptr::null_mut()
        };
        decoder::hd_reframe(
            &mut a,
            buffer,
            main,
            target.w,
            target.h,
            pic.look,
            pic.texture,
        );
        if let Some(left) = left {
            let into = if resized {
                buffer.add(offset)
            } else {
                ptr::null_mut()
            };
            decoder::hd_reframe(
                &mut b,
                into,
                left,
                target.w,
                target.h,
                pic.look,
                pic.texture,
            );
        }
        let first = if left.is_some() {
            ptr::from_ref(&b)
        } else {
            ptr::null()
        };
        Some(s.output.redraw?(s.output.state, &a, first, stats))
    }
}

pub(crate) fn compare_frame(
    pic: Picture,
    unavailable: &mut i32,
    coverage: &mut i32,
) -> *mut Surface {
    let s = state();
    if !compare_ready(s.timeline.viewer_tick)
        || !mode::valid(pic.height, pic.aspect)
        || !(0..TEXTURE_MODES).contains(&pic.texture)
    {
        return ptr::null_mut();
    }
    *unavailable = 0;
    *coverage = 0;
    if pic.height == 0 {
        return original(pic.look);
    }
    let Some(current) = s.output.enter(s.owner) else {
        return ptr::null_mut();
    };
    let mut stats = Stats::default();
    let preview = compare(s, &pic, &mut stats).unwrap_or(0);
    if preview == s.timeline.display_texture {
        update(|s| s.timeline.display_texture = 0)
    }
    let surface = s.output.read(preview);
    drop(current);
    if surface.is_null() {
        return surface;
    }
    // SAFETY: renderer readback transfers exclusive ownership. A saved
    // image uses opaque, top-down RGBA irrespective of in-game blending.
    unsafe {
        if (*surface).format != RGBA32 || !SDL_FlipSurface(surface, 2) {
            SDL_DestroySurface(surface);
            return ptr::null_mut();
        }
        let bmp = &*surface;
        for y in 0..bmp.h as usize {
            let row = bmp.pixels.cast::<u8>().add(y * bmp.pitch as usize);
            for x in 0..bmp.w as usize {
                row.add(x * 4 + 3).write(255)
            }
        }
        let aa = if stats.msaa == 0 { pic.look & AA } else { 0 };
        *unavailable = aa | stats.missing_details as i32;
        if pic.texture != 0 {
            if stats.art_draws == 0 {
                *coverage = 2
            } else if stats.art_deferred != 0 || stats.art_failures != 0 {
                *coverage = 1
            }
        }
        let count = s.timeline.counts.submitted;
        if pic.texture != 0 || stats.art_failures != 0 {
            crate::log!(
                "texture freeze={count} mode={} uploads={} bytes={} draws={} failures={}",
                pic.texture,
                stats.art_uploads,
                stats.art_bytes,
                stats.art_draws,
                stats.art_failures
            );
        }
        crate::log!(
            "appearance preview frame={count} look={} size={}x{} serial={} msaa={}",
            pic.look,
            bmp.w,
            bmp.h,
            s.timeline.comparison.serial,
            stats.msaa
        );
    }
    surface
}
