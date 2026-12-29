//! A comparison owns one original and the two most recent HD readbacks.
//! Replace a frame only after its SDL upload has succeeded. Saving always
//! borrows full-size pixels before crop, zoom and controls.
use super::{draw::canvas, *};
use crate::{
    dialogs::{
        compare::{Command, Comparison},
        paint::{Image, Paint},
        picture::{self, Picture},
    },
    render::output::Pixels,
    sdl_ffi::{events, video::*},
};

#[cfg(not(feature = "module-tests"))]
use crate::render_ffi::presentation as scene;
#[cfg(feature = "module-tests")]
mod scene {
    use super::*;
    unsafe extern "C" {
        fn fc_scene_compare_start(height: *mut i32, aspect: *mut i32) -> i32;
        fn fc_scene_compare_frame(
            pic: Picture,
            unavailable: *mut i32,
            coverage: *mut i32,
        ) -> *mut Surface;
        pub fn fc_scene_prepare_textures();
    }
    pub fn compare_start() -> Option<(i32, i32)> {
        let (mut h, mut a) = (0, 0);
        // SAFETY: the desktop harness writes the frozen output IDs.
        (unsafe { fc_scene_compare_start(&mut h, &mut a) } != 0).then_some((h, a))
    }
    pub fn compare_frame(pic: Picture, unavailable: &mut i32, coverage: &mut i32) -> *mut Surface {
        // SAFETY: the fixture transfers a fresh surface on success.
        unsafe { fc_scene_compare_frame(pic, unavailable, coverage) }
    }
}

struct Frame {
    image: Image,
    surface: *mut Surface,
    texture: Handle,
}
impl Drop for Frame {
    fn drop(&mut self) {
        // SAFETY: each cached frame is owned exactly once, and retired
        // before closing the presenter or its renderer.
        unsafe {
            if !self.texture.is_null() {
                SDL_DestroyTexture(self.texture)
            }
            SDL_DestroySurface(self.surface)
        }
    }
}
impl Frame {
    fn load(renderer: Handle, picture: Picture) -> Option<Self> {
        let (mut unavailable, mut coverage) = (0, 0);
        let surface = scene::compare_frame(picture, &mut unavailable, &mut coverage);
        // SAFETY: a successful readback transfers this surface to us.
        let pixels = unsafe { surface.as_ref() }?;
        let size = Pixels {
            w: pixels.w,
            h: pixels.h,
        };
        let image = Image {
            picture,
            size,
            unavailable,
            coverage,
        };
        // SAFETY: upload from a live surface to this visit's renderer.
        let texture = unsafe { SDL_CreateTextureFromSurface(renderer, surface) };
        let frame = Self {
            image,
            surface,
            texture,
        };
        if texture.is_null() || !unsafe { SDL_SetTextureBlendMode(texture, 0) } {
            return None;
        }
        Some(frame)
    }
    fn label(&self) -> &'static core::ffi::CStr {
        let pic = self.image.picture;
        if pic.height == 0 {
            c"original"
        } else {
            match pic.preset() {
                picture::CLASSIC => c"hd-classic",
                picture::ENHANCED => c"enhanced",
                _ => c"custom",
            }
        }
    }
    fn show(&self, r: Handle, c: &Comparison) -> bool {
        let mut output = Pixels::default();
        // SAFETY: the modal owns this renderer and its uploaded texture.
        unsafe {
            if !SDL_GetCurrentRenderOutputSize(r, &mut output.w, &mut output.h)
                || output.w < 2
                || output.h < 2
            {
                return false;
            }
            let (w, h) = (output.w as f32, output.h as f32);
            let (x, y) = (self.image.size.w as f32, self.image.size.h as f32);
            let scale = (w / x).min(h / y);
            let dest = FRect {
                x: (w - x * scale) / 2.,
                y: (h - y * scale) / 2.,
                w: x * scale,
                h: y * scale,
            };
            let crop = FRect {
                x: x / 3.,
                y: y / 3.,
                w: x / 3.,
                h: y / 3.,
            };
            if !SDL_SetTextureScaleMode(self.texture, i32::from(!c.zoom && !c.original))
                || !SDL_SetRenderDrawColor(r, 0, 0, 0, 255)
                || !SDL_RenderClear(r)
                || !SDL_RenderTexture(
                    r,
                    self.texture,
                    if c.zoom { &crop } else { ptr::null() },
                    &dest,
                )
            {
                return false;
            }
            if !c.hidden {
                let b = c.bounds(output);
                let fit = Rect {
                    x: b.x,
                    y: b.y,
                    w: b.w,
                    h: b.h,
                };
                let pad = host::pad_hints();
                if !canvas(r, fit, |brush| Paint(brush).comparison(c, self.image, pad)) {
                    return false;
                }
            }
            SDL_RenderPresent(r)
        }
    }
}
#[derive(Default)]
struct Frames([Option<Frame>; 3]);
impl Frames {
    fn get(&mut self, r: Handle, pic: Picture) -> Option<usize> {
        let slot = usize::from(pic.height != 0);
        let matches = |f: &Frame| f.image.picture == pic;
        if self.0[slot].as_ref().is_some_and(matches) {
            return Some(slot);
        }
        if slot != 0 && self.0[2].as_ref().is_some_and(matches) {
            self.0.swap(1, 2);
            return Some(1);
        }
        let next = Frame::load(r, pic)?;
        if slot != 0 {
            self.0[2] = self.0[1].take()
        }
        self.0[slot] = Some(next);
        Some(slot)
    }
    fn save(&mut self, r: Handle, c: &Comparison, pair: bool) -> &'static [u8] {
        let first = if pair || c.original {
            self.get(r, c.original_pic())
        } else {
            None
        };
        let other = if pair || !c.original {
            self.get(r, c.hd)
        } else {
            None
        };
        if pair && (first.is_none() || other.is_none()) {
            return b"PAIR UNAVAILABLE. TRY A LOWER SIZE.";
        }
        let a = first.or(other).and_then(|i| self.0[i].as_ref());
        let b = other.filter(|_| pair).and_then(|i| self.0[i].as_ref());
        // SAFETY: both full-size surfaces and static labels survive this
        // synchronous save. No additional readback or SDL pump occurs.
        if a.is_none_or(|a| unsafe {
            !screenshots::save((a.surface, a.label()), b.map(|b| (b.surface, b.label())))
        }) {
            b"SAVE FAILED. CHECK DISK SPACE AND ACCESS."
        } else if pair {
            b"PAIR SAVED IN OPENFCENGINE-SCREENSHOTS"
        } else {
            b"SAVED IN OPENFCENGINE-SCREENSHOTS"
        }
    }
}
fn command(c: &mut Comparison, w: Handle, e: &Event) -> Option<Command> {
    if let Some((y, flipped)) = e.wheel() {
        c.wheel(y, flipped)
    }
    if let Some((key, mods, false)) = e.key_press() {
        return c.key(key, mods);
    }
    let (button, x, y) = if let Some((x, y)) = e.motion() {
        (None, x, y)
    } else if e.kind() == events::MOUSE_DOWN {
        let (b, x, y) = e.mouse_button()?;
        (Some(b), x, y)
    } else {
        return None;
    };
    let hit = input::sizes(w).map_or(-1, |(size, output)| c.hit(size, output, x, y));
    c.mouse(button, hit)
}

fn run(window: Handle, r: Handle, c: &mut Comparison, frames: &mut Frames, check: Check) -> i32 {
    let mut pad = host::connected();
    let mut redraw = true;
    let mut last = *c;
    let mut slot = None;
    while !host::closing() && check.is_none_or(|f| f(ptr::null_mut()) >= 0) {
        if redraw {
            let first = slot.is_none();
            if let Some(next) = frames.get(r, c.picture()) {
                slot = Some(next)
            } else if first {
                return -1;
            } else {
                *c = last;
                c.message = Some(b"VIEW UNAVAILABLE. TRY A LOWER SIZE.");
                c.hidden = false;
            }
            host::cursor(!c.hidden);
            if !frames.0[slot.unwrap()]
                .as_ref()
                .is_some_and(|frame| frame.show(r, c))
            {
                return -1;
            }
            if first
                || last.hd != c.hd
                || last.original != c.original
                || last.hidden != c.hidden
                || last.zoom != c.zoom
            {
                crate::log!(
                    "appearance inspect={} hidden={} zoom={} focus={} texture={} original={}",
                    c.hd.look,
                    c.hidden as i32,
                    c.zoom as i32,
                    c.focus,
                    c.hd.texture,
                    c.original as i32
                )
            }
            last = *c;
            redraw = false
        }
        host::pump(Mode::Panel);
        if pad != host::connected() {
            pad = host::connected();
            if !pad {
                host::disconnect()
            }
            redraw = true
        }
        if !host::drive() {
            break;
        }
        let Some(e) = Event::wait(12) else { continue };
        redraw |= host::update_hints(&e);
        match e.kind() {
            events::QUIT | events::CLOSE => {
                host::close();
                break;
            }
            events::RESIZED
            | events::PIXELS_CHANGED
            | events::SCALE_CHANGED
            | events::EXPOSED
            | events::RESTORED => redraw = true,
            _ => {}
        }
        let action = command(c, window, &e);
        if action.is_none() && c.focus == last.focus && c.picker == last.picker {
            continue;
        }
        c.message = None;
        redraw = true;
        if action.is_some() || last.picker < 0 && c.picker >= 0 {
            click()
        }
        match action {
            None => {}
            Some(Command::Done) => return 1,
            Some(cmd @ (Command::Save | Command::Pair)) => {
                c.message = Some(frames.save(r, c, cmd == Command::Pair));
                c.hidden = false
            }
            Some(cmd) => {
                let reverse = e.key_press().is_some_and(|(_, mods, _)| mods.shift());
                let unavailable = frames.0[slot.unwrap()].as_ref().unwrap().image.unavailable;
                c.change(cmd, reverse, unavailable)
            }
        }
    }
    0
}

pub(super) fn compare(look: &mut i32, texture: &mut i32, replay: bool, check: Check) -> i32 {
    let window = window::current();
    if active() || pause_ffi::inspecting() || window.is_null() {
        return -1;
    }
    // SAFETY: these handles remain owned by the active SDL window for
    // this visit. Restore both cursor and renderer state before release.
    let renderer = unsafe { SDL_GetRenderer(window) };
    let Some(canvas) = (unsafe { sdl_ffi::canvas::Canvas::borrow(renderer, ptr::null_mut()) })
    else {
        return -1;
    };
    let Some((height, aspect)) = scene::compare_start() else {
        return -1;
    };
    let mut c = Comparison::new(
        Picture {
            height,
            aspect,
            look: *look,
            texture: *texture,
        },
        replay,
    );
    let mut frames = Frames::default();
    let cursor = host::Pointer::save();
    let color = canvas.color();
    let result = run(window, renderer, &mut c, &mut frames, check);
    if result > 0 && !c.preview_only {
        *look = c.hd.look;
        *texture = c.hd.texture
    }
    drop(cursor);
    canvas.set_color(color);
    drop(frames);
    host::pump(Mode::Off);
    let word = match result {
        -1 => "failed",
        1 => "keep",
        _ => "cancel",
    };
    crate::log!(
        "appearance comparison {} look={} texture={}",
        word,
        *look,
        *texture
    );
    result
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_panel_compare(look: *mut i32, texture: *mut i32) -> i32 {
    // SAFETY: the frontend lends two independent draft fields.
    unsafe { compare(&mut *look, &mut *texture, false, None) }
}
pub(super) fn replay(mut look: i32, mut texture: i32, check: Check) -> i32 {
    let result = compare(&mut look, &mut texture, true, check);
    #[cfg(not(feature = "module-tests"))]
    scene::fc_scene_prepare_textures();
    #[cfg(feature = "module-tests")]
    // SAFETY: desktop fixture marks the warmup after replay comparison.
    unsafe {
        scene::fc_scene_prepare_textures()
    };
    result
}
pub fn compare_replay(look: i32, texture: i32, check: Check) -> i32 {
    #[cfg(not(feature = "module-tests"))]
    {
        replay(look, texture, check)
    }
    #[cfg(feature = "module-tests")]
    {
        unsafe extern "C" {
            fn fc_panel_compare_replay(look: i32, texture: i32, check: Check) -> i32;
        }
        // SAFETY: viewer fixtures can replace the desktop comparison.
        unsafe { fc_panel_compare_replay(look, texture, check) }
    }
}
