//! Copy diagnostic frames while SDL still owns the submitted image.
//! Idle frames count for the probe, but only playable frames enter reports.
use super::{FRAMES, probe};
use crate::{
    actors::{CLOCK, DELTA},
    lifecycle,
    render_ffi::presentation,
    sdl_ffi::{
        canvas::SDL_SaveBMP,
        video::{RGB565, SDL_CreateSurfaceFrom, SDL_DestroySurface},
    },
};
use alloc::ffi::CString;
use core::{ffi::CStr, fmt::Write, sync::atomic::Ordering::Relaxed};

struct Image {
    pixels: *const u8,
    width: i32,
    height: i32,
    pitch: i32,
}

impl Image {
    /// The frame callback keeps its pixels readable through this call.
    unsafe fn save(&self, rgb: bool, name: core::fmt::Arguments<'_>) -> bool {
        const XRGB1555: u32 = 0x15130f02;
        let dir = probe::dir();
        if dir.is_null() || self.pixels.is_null() {
            return false;
        }
        // SAFETY: the probe owns this terminated directory until exit.
        let mut path = unsafe { CStr::from_ptr(dir) }.to_bytes().to_vec();
        let mut file = [0u8; 32];
        let mut label = crate::stdio::Text(&mut file);
        if label.write_fmt(name).is_err() {
            return false;
        }
        path.push(b'/');
        path.extend_from_slice(CStr::from_bytes_until_nul(&file).unwrap().to_bytes());
        let Ok(path) = CString::new(path) else {
            return false;
        };
        let format = if rgb { RGB565 } else { XRGB1555 };
        // SAFETY: wrap the pitched SDL framebuffer without copying or
        // owning the pixels. Destroy this borrowed view before returning.
        unsafe {
            let surface = SDL_CreateSurfaceFrom(
                self.width,
                self.height,
                format,
                self.pixels.cast_mut().cast(),
                self.pitch,
            );
            if surface.is_null() {
                return false;
            }
            let stored = SDL_SaveBMP(surface, path.as_ptr());
            SDL_DestroySurface(surface);
            stored
        }
    }
}

/// A replay sample is always a tightly packed 640 by 480 RGB565 frame.
pub(crate) unsafe fn sample_picture(pixels: *const u8, tick: u32) {
    if !probe::selected(tick) {
        return;
    }
    let image = Image {
        pixels,
        width: 640,
        height: 480,
        pitch: 1280,
    };
    // SAFETY: the reader holds the complete frame until the callback returns.
    if !unsafe { image.save(true, format_args!("sample-{tick:07}.bmp")) } {
        super::fatal(c"replay image capture")
    }
}

fn submit(image: &Image, classic: bool, timing: crate::session_ffi::Delivery) {
    let (clock, delta, media_id) = lifecycle::world(|r| {
        (
            r.u32(CLOCK),
            r.u32(DELTA),
            r.u32(crate::stream::portrait::RADIO_STREAM),
        )
    });
    let (media_origin, media_flags) =
        crate::stream_ffi::STREAM.with(|s| (s.frame_start(), u32::from(s.flags())));
    let tick = if crate::capture_ffi::active::fc_record_status() == 1 {
        crate::replay_ffi::reader::visit::tick()
    } else {
        0
    };
    let sample = crate::report::Sample {
        tick,
        update: lifecycle::updates(),
        clock,
        delta,
        gap_us: timing.gap_us,
        update_draw_us: timing.update_draw_us,
        draw_submit_us: timing.draw_submit_us,
        media_id,
        media_origin,
        media_flags,
    };
    let adjusted = if classic {
        crate::pause_ffi::fc_panel_software_picture()
    } else {
        core::ptr::null()
    };
    let (pixels, pitch) = if adjusted.is_null() {
        (image.pixels, image.pitch)
    } else {
        (adjusted, 1280)
    };
    let identity = super::identity();
    // SAFETY: a playable frame passed the layout check. The adjusted view,
    // paths and identity remain valid for the duration of this submission.
    unsafe {
        crate::report_ffi::fc_report_submit(
            sample,
            pixels,
            pitch,
            probe::dir(),
            identity.as_ptr().cast(),
        )
    }
}

pub(crate) unsafe fn frame(pixels: *const u8, width: i32, height: i32, pitch: i32, bpp: i32) {
    let image = Image {
        pixels,
        width,
        height,
        pitch,
    };
    let classic = !presentation::active();
    let valid = !pixels.is_null() && width == 640 && height == 480 && bpp == 16 && pitch >= 1280;
    let timing = crate::session_ffi::fc_timing_submit(
        valid.into(),
        classic.into(),
        lifecycle::world(|r| r.u32(DELTA)),
    );
    if classic {
        // SAFETY: the panel sees the same dimensions and pitch as the callback.
        unsafe {
            crate::pause_ffi::fc_panel_game_frame(pixels, width, height, pitch, bpp);
        }
    }
    if timing.playable != 0 {
        submit(&image, classic, timing);
    }
    if bpp == 16 && probe::capturing() {
        let ms = super::elapsed();
        if probe::capture(ms) {
            let rgb = lifecycle::world(|r| r.u8(crate::render::RGB565) != 0);
            // SAFETY: SDL provided this 16-bit image and its row stride.
            if !unsafe { image.save(rgb, format_args!("{ms:06}.bmp")) } {
                crate::log!("capture error");
                unsafe { super::exit(73) }
            }
            crate::log!("snap {} ms={ms} format={}", FRAMES.load(Relaxed), rgb as u8);
        }
    }
    let frames = FRAMES.fetch_add(1, Relaxed).wrapping_add(1);
    if frames < 5 || frames.is_multiple_of(500) {
        crate::log!(
            "frame {frames} {width}x{height} pitch={pitch} bpp={bpp} elapsed={}",
            super::elapsed()
        );
    }
}
