//! A small SDL texture cache shared between the setup window, Pause
//! and screenshots. Unavailable render targets fall back to direct paint.
use super::{Handle, current, host};
use crate::{
    dialogs::{
        self, font,
        paint::{self, Border, Frame, Paint},
    },
    exclusive::State,
    render::output::menu_edge,
    sdl_ffi::{
        canvas::{self, Canvas, Filter, Texture},
        video::*,
    },
};
use core::{ffi::CStr, ptr};

#[derive(Default)]
struct Cache {
    owner: usize,
    font: Option<Texture>,
    art: usize,
    fit: Rect,
    design: Option<Border>,
}
impl Cache {
    fn art(&self) -> Handle {
        ptr::with_exposed_provenance_mut(self.art)
    }
    fn discard(&mut self) {
        if self.art != 0 {
            // SAFETY: this cache has sole ownership until renderer close.
            unsafe { SDL_DestroyTexture(self.art()) };
            self.art = 0;
            self.design = None
        }
    }
    fn clear(&mut self) {
        self.discard();
        if let Some(texture) = self.font.take() {
            // SAFETY: the screen retires the cache before closing SDL.
            unsafe { texture.retire() }
        }
        *self = Self::default()
    }
    fn prepare(&mut self, canvas: &Canvas, fit: Rect) -> Option<Handle> {
        if self.owner != canvas.id() {
            self.clear();
            self.owner = canvas.id()
        }
        if self.font.is_none() {
            self.font = canvas.upload(
                (5 * font::ALPHABET.len()) as i32,
                7,
                Filter::Glyphs,
                |pixels, pitch| {
                    for (i, glyph) in font::GLYPHS.iter().enumerate() {
                        for (y, &bits) in glyph.iter().enumerate() {
                            for x in 0..5 {
                                pixels[y * pitch + 5 * i + x] =
                                    if bits & (16 >> x) == 0 { 0 } else { u32::MAX }
                            }
                        }
                    }
                    true
                },
            )
        }
        if self.fit.w != fit.w || self.fit.h != fit.h {
            self.discard()
        }
        self.fit = fit;
        self.font.as_ref()?.get(canvas)
    }
}
static CACHE: State<Option<Cache>> = State::new(None);
#[cfg(feature = "module-tests")]
pub(super) fn snapshot() -> (Handle, Handle, Handle, Rect) {
    CACHE
        .try_with(|entry| {
            let c = entry.as_ref()?;
            let r = ptr::with_exposed_provenance_mut(c.owner);
            let font = unsafe { Canvas::borrow(r, ptr::null_mut()) }
                .and_then(|canvas| c.font.as_ref()?.get(&canvas));
            Some((r, c.art(), font.unwrap_or_default(), c.fit))
        })
        .flatten()
        .unwrap_or_default()
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_panel_close() {
    CACHE.try_with(|entry| {
        if let Some(mut old) = entry.take() {
            old.clear()
        }
    });
}
pub(super) struct Brush<'a> {
    renderer: Handle,
    font: Handle,
    cache: &'a mut Cache,
    failed: bool,
}
impl Brush<'_> {
    fn area(&self, b: dialogs::Rect) -> FRect {
        let fit = self.cache.fit;
        let left = menu_edge(b.x, 1280, fit.w);
        let right = menu_edge(b.x + b.w, 1280, fit.w);
        let y = menu_edge(b.y, 960, fit.h);
        let bottom = menu_edge(b.y + b.h, 960, fit.h);
        FRect {
            x: (fit.x + left) as f32,
            y: (fit.y + y) as f32,
            w: (right - left) as f32,
            h: (bottom - y) as f32,
        }
    }
    fn fill_box(&mut self, b: &FRect, color: u32) {
        let [a, r, g, blue] = color.to_be_bytes();
        // SAFETY: this renderer and rectangle outlive each synchronous draw.
        self.failed |= unsafe {
            !SDL_SetRenderDrawColor(self.renderer, r, g, blue, a)
                || !SDL_RenderFillRect(self.renderer, b)
        };
    }
}
fn destination(b: Rect) -> FRect {
    FRect {
        x: b.x as f32,
        y: b.y as f32,
        w: b.w as f32,
        h: b.h as f32,
    }
}
impl paint::Canvas for Brush<'_> {
    fn fill(&mut self, area: dialogs::Rect, color: u32) {
        let dst = self.area(area);
        if dst.w > 0. && dst.h > 0. {
            self.fill_box(&dst, color)
        }
    }
    fn letters(&mut self, (mut x, y): (i32, i32), text: &[u8], size: i32, step: i32, ink: u32) {
        let [_, r, g, b] = ink.to_be_bytes();
        // SAFETY: the cache holds the glyph sheet and renderer throughout
        // the paint. Each source fits the five-by-seven grid built above.
        unsafe {
            self.failed |= !SDL_SetTextureColorMod(self.font, r, g, b);
            for &byte in text {
                if byte != b' '
                    && let Some(i) = font::glyph(byte)
                {
                    let src = FRect {
                        x: (5 * i) as f32,
                        y: 0.,
                        w: 5.,
                        h: 7.,
                    };
                    let dst = self.area(dialogs::Rect::new(x, y, 5 * size, 7 * size));
                    self.failed |= !SDL_RenderTexture(self.renderer, self.font, &src, &dst)
                }
                x += step;
            }
        }
    }
    fn border(&mut self, design: Border) {
        let r = self.renderer;
        let fit = self.cache.fit;
        // SAFETY: cache ownership is exclusive during paint, and SDL
        // retains the previous target until we restore it below.
        unsafe {
            if self.cache.art == 0 || self.cache.design != Some(design) {
                if self.cache.art == 0 {
                    self.cache.art =
                        SDL_CreateTexture(r, canvas::ARGB8888, 2, fit.w, fit.h).expose_provenance()
                }
                let previous = SDL_GetRenderTarget(r);
                let art = self.cache.art();
                if art.is_null() || !SDL_SetTextureBlendMode(art, 1) || !SDL_SetRenderTarget(r, art)
                {
                    self.cache.discard();
                    Paint(self).decorate(design);
                    return;
                }
                self.cache.fit = Rect { x: 0, y: 0, ..fit };
                self.failed |= !SDL_SetRenderDrawColor(r, 0, 0, 0, 0) || !SDL_RenderClear(r);
                Paint(self).decorate(design);
                self.cache.fit = fit;
                self.failed |= !SDL_SetRenderTarget(r, previous);
                if self.failed {
                    self.cache.discard();
                    return;
                }
                self.cache.design = Some(design);
            }
            self.failed |= !SDL_RenderTexture(r, self.cache.art(), ptr::null(), &destination(fit))
        }
    }
}
/// Borrow a renderer for one paint only. No raw element of its cache
/// may escape to the modal owner.
pub(super) fn canvas(renderer: Handle, fit: Rect, paint: impl FnOnce(&mut Brush<'_>)) -> bool {
    if fit.w < 1 || fit.h < 1 {
        return false;
    }
    // SAFETY: the SDL presenter owns the renderer for this synchronous visit.
    let Some(canvas) = (unsafe { Canvas::borrow(renderer, ptr::null_mut()) }) else {
        return false;
    };
    CACHE
        .try_with(|slot| {
            let cache = slot.get_or_insert_with(Cache::default);
            let Some(font) = cache.prepare(&canvas, fit) else {
                return false;
            };
            let mut brush = Brush {
                renderer,
                font,
                cache,
                failed: false,
            };
            paint(&mut brush);
            !brush.failed
        })
        .unwrap_or(false)
}

/// The live scoreboard keeps its own clock and shortcut bindings. Paint
/// over the old prompt in the same viewport that maps pointer events.
#[cfg(not(feature = "module-tests"))]
pub(crate) fn local_results(renderer: Handle, fit: Rect) -> bool {
    use crate::input_ffi::pad;

    let Some(buttons) = crate::input_ffi::with(|d| d.results) else {
        return false;
    };
    let footer = if pad::connected() && pad::direct() {
        buttons.footer.with_pad(pad::layout())
    } else {
        buttons.footer
    };
    let painted = canvas(renderer, fit, |brush| {
        Paint(brush).draw(&Frame {
            dialog: &footer.view(),
            cursor: &buttons.cursor,
            connected: false,
            build: &[],
        });
    });
    if !painted {
        crate::input_ffi::with(|d| d.results = None);
    }
    painted
}

fn capture(renderer: Handle, fit: Rect) {
    let path = host::capture_path();
    // SAFETY: read back this renderer and own both new surfaces until
    // synchronous saving finishes. The path has a trailing zero.
    unsafe {
        let frame = canvas::SDL_RenderReadPixels(renderer, &fit);
        if frame.is_null() {
            return;
        }
        let image = SDL_ConvertSurface(frame, canvas::ARGB8888);
        if !image.is_null() {
            canvas::SDL_SaveBMP(image, path.as_ptr().cast());
            SDL_DestroySurface(image)
        }
        SDL_DestroySurface(frame)
    }
}

pub(super) unsafe extern "C" fn overlay(
    renderer: Handle,
    fit: *const Rect,
    shade: *const FRect,
    tint: u32,
) -> i32 {
    // SAFETY: Pause and the setup screen borrow their live rectangles
    // for the modal callback on the SDL thread.
    unsafe {
        let fit = *fit;
        let shade = &*shade;
        current(|live| {
            live.painted.set(false);
            let connected = host::connected();
            let build = host::build();
            let build = CStr::from_bytes_until_nul(&build)
                .unwrap_or_default()
                .to_bytes();
            let cursor = live.cursor.get();
            let ok = canvas(renderer, fit, |brush| {
                let mut blend = 0;
                let (mut r, mut g, mut b, mut a) = (0, 0, 0, 0);
                if !canvas::SDL_GetRenderDrawBlendMode(renderer, &mut blend)
                    || !canvas::SDL_GetRenderDrawColor(renderer, &mut r, &mut g, &mut b, &mut a)
                {
                    brush.failed = true;
                    return;
                }
                brush.failed = !SDL_SetRenderDrawBlendMode(renderer, 1);
                if !brush.failed
                    && live.view(|d| matches!(d.page, dialogs::Page::Results)) != Some(true)
                {
                    brush.fill_box(shade, tint)
                }
                if !brush.failed {
                    brush.failed = !SDL_SetRenderDrawBlendMode(renderer, 0)
                }
                if live
                    .view(|dialog| {
                        Paint(brush).draw(&Frame {
                            dialog,
                            cursor: &cursor,
                            connected,
                            build,
                        })
                    })
                    .is_none()
                {
                    brush.failed = true
                }
                SDL_SetRenderDrawBlendMode(renderer, blend);
                SDL_SetRenderDrawColor(renderer, r, g, b, a);
            });
            live.painted.set(ok);
            if ok && live.capture.get() {
                capture(renderer, fit)
            }
            i32::from(ok)
        })
        .unwrap_or(0)
    }
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_panel_paint"))]
pub(crate) unsafe extern "C" fn paint(renderer: Handle, fit: *const Rect, extended: i32) {
    // SAFETY: the setup renderer supplied the fitted menu rectangle.
    let mut shade = destination(unsafe { *fit });
    if extended != 0 {
        shade.x = 0.;
        shade.w = extended as f32
    }
    unsafe { overlay(renderer, fit, &shade, 0x99000416) };
}

#[cfg(not(feature = "module-tests"))]
pub(crate) fn ribbon(text: &[u8], scale: i32, flip: bool) -> *mut Surface {
    if !(1..=55).contains(&text.len()) || !(1..=8).contains(&scale) {
        return ptr::null_mut();
    }
    let w = (text.len() as i32 * 6 + 5) * scale;
    let h = 13 * scale;
    // SAFETY: SDL allocates packed RGBA rows here. The bounded caption
    // and scale fit the checked pitch and height. Hand ownership to the
    // caller only once all pixels have been written.
    unsafe {
        let surface = SDL_CreateSurface(w, h, RGBA32);
        if surface.is_null() {
            return ptr::null_mut();
        }
        let s = &*surface;
        let base = s.pixels.cast::<u32>();
        if base.is_null() || !base.is_aligned() || s.pitch < 4 * w || s.pitch % 4 != 0 {
            SDL_DestroySurface(surface);
            return ptr::null_mut();
        }
        let stride = s.pitch as usize / 4;
        let pixels = core::slice::from_raw_parts_mut(base, stride * h as usize);
        let scale = scale as usize;
        let edge = u32::from_ne_bytes([29, 116, 218, 255]);
        let fill = u32::from_ne_bytes([3, 14, 35, 255]);
        let ink = u32::from_ne_bytes([189, 226, 255, 255]);
        for (y, row) in pixels.chunks_exact_mut(stride).enumerate() {
            row[..w as usize].fill(if y < scale || y >= 12 * scale {
                edge
            } else {
                fill
            });
            if !(3 * scale..10 * scale).contains(&y) {
                continue;
            }
            let line = y / scale - 3;
            for (i, &letter) in text.iter().enumerate() {
                let Some(index) = font::glyph(letter) else {
                    continue;
                };
                let mask = font::GLYPHS[index][if flip { 6 - line } else { line }];
                for x in 0..5 {
                    if mask & (16 >> x) != 0 {
                        let start = (3 + 6 * i + x) * scale;
                        row[start..start + scale].fill(ink)
                    }
                }
            }
        }
        surface
    }
}
