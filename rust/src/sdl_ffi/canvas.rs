//! Immediate SDL renderer operations for the setup screen and dialogs.
//! Textures are owned by one renderer. Its close hook empties the menu
//! caches before SDL destroys the renderer, even across a window restart.
use super::video::{
    self, FRect, Rect, SDL_RenderFillRect, SDL_SetRenderDrawBlendMode, SDL_SetTextureColorMod,
    Surface,
};
use core::{
    ffi::{CStr, c_char, c_void},
    ptr::{self, NonNull},
};

unsafe extern "C" {
    pub(crate) fn SDL_GetRenderDrawColor(
        renderer: *mut c_void,
        r: *mut u8,
        g: *mut u8,
        b: *mut u8,
        a: *mut u8,
    ) -> bool;
    pub(crate) fn SDL_GetRenderDrawBlendMode(renderer: *mut c_void, mode: *mut u32) -> bool;
    fn SDL_RenderRect(renderer: *mut c_void, area: *const FRect) -> bool;
    fn SDL_RenderFillRects(renderer: *mut c_void, areas: *const FRect, count: i32) -> bool;
    fn SDL_RenderLine(renderer: *mut c_void, x1: f32, y1: f32, x2: f32, y2: f32) -> bool;
    pub(crate) fn SDL_RenderReadPixels(renderer: *mut c_void, area: *const Rect) -> *mut Surface;
    pub(crate) fn SDL_SaveBMP(surface: *mut Surface, path: *const c_char) -> bool;
}

pub(crate) const ARGB8888: u32 = 0x16362004;
const BLEND: u32 = 1;
pub(crate) enum Filter {
    Nearest,
    Glyphs,
    Linear,
    Default,
}

pub(crate) struct Canvas {
    renderer: NonNull<c_void>,
    base: *mut c_void,
}

/// A cache entry can hold an opaque handle across frames. No SDL borrow
/// survives a frame and no texture is used by a different renderer.
pub(crate) struct Texture {
    owner: usize,
    handle: usize,
}

impl Texture {
    pub(crate) fn get(&self, canvas: &Canvas) -> Option<*mut c_void> {
        (canvas.id() == self.owner).then(|| ptr::with_exposed_provenance_mut(self.handle))
    }
}

impl Canvas {
    /// Borrow the active renderer on its SDL thread. The caller must
    /// retain the renderer and optional base for the entire visit.
    pub(crate) unsafe fn borrow(renderer: *mut c_void, base: *mut c_void) -> Option<Self> {
        Some(Self {
            renderer: NonNull::new(renderer)?,
            base,
        })
    }

    pub(crate) fn id(&self) -> usize {
        self.renderer.as_ptr().expose_provenance()
    }

    pub(crate) fn upload(
        &self,
        w: i32,
        h: i32,
        filter: Filter,
        fill: impl FnOnce(&mut [u32], usize) -> bool,
    ) -> Option<Texture> {
        if w <= 0 || h <= 0 {
            return None;
        }
        // SAFETY: ask SDL for a software surface of packed 32-bit pixels.
        let raw = NonNull::new(unsafe { video::SDL_CreateSurface(w, h, ARGB8888) })?;
        // SAFETY: this function owns the fresh surface. Bound the slice
        // by the allocated row stride and release it before the upload.
        let ready = unsafe {
            let surface = raw.as_ref();
            let pixels = surface.pixels.cast::<u32>();
            let pitch = surface.pitch;
            if pixels.is_null()
                || !pixels.is_aligned()
                || pitch <= 0
                || pitch % 4 != 0
                || pitch / 4 < w
                || isize::try_from(i64::from(pitch) * i64::from(h)).is_err()
            {
                false
            } else {
                let stride = (pitch / 4) as usize;
                fill(
                    core::slice::from_raw_parts_mut(pixels, stride * h as usize),
                    stride,
                )
            }
        };
        // SAFETY: CreateTextureFromSurface copies pixels synchronously.
        // Destroy the surface on either outcome, including a failed fill.
        let texture = unsafe {
            let texture = if ready {
                video::SDL_CreateTextureFromSurface(self.renderer.as_ptr(), raw.as_ptr())
            } else {
                ptr::null_mut()
            };
            video::SDL_DestroySurface(raw.as_ptr());
            NonNull::new(texture)?
        };
        // SAFETY: both settings apply to the freshly owned texture.
        unsafe {
            let blend = video::SDL_SetTextureBlendMode(texture.as_ptr(), BLEND);
            let scaled = matches!(filter, Filter::Default)
                || video::SDL_SetTextureScaleMode(
                    texture.as_ptr(),
                    matches!(filter, Filter::Linear).into(),
                );
            if matches!(filter, Filter::Glyphs) && !(blend && scaled) {
                video::SDL_DestroyTexture(texture.as_ptr());
                return None;
            }
        }
        Some(Texture {
            owner: self.id(),
            handle: texture.as_ptr().expose_provenance(),
        })
    }

    pub(crate) fn discard(&self, slot: &mut Option<Texture>) {
        if let Some(raw) = slot.take().and_then(|texture| texture.get(self)) {
            // SAFETY: taking the unique entry invalidates its cache slot.
            unsafe { video::SDL_DestroyTexture(raw) }
        }
    }

    pub(crate) fn tint(&self, texture: &Texture, color: u32) {
        if let Some(raw) = texture.get(self) {
            let [_, red, green, blue] = color.to_be_bytes();
            // SAFETY: the live cache entry belongs to this renderer.
            unsafe {
                SDL_SetTextureColorMod(raw, red, green, blue);
            }
        }
    }

    pub(crate) fn image(&self, texture: &Texture, source: Option<FRect>, target: FRect) -> bool {
        let Some(raw) = texture.get(self) else {
            return false;
        };
        // SAFETY: both rectangles stay live through this render call.
        unsafe {
            video::SDL_RenderTexture(
                self.renderer.as_ptr(),
                raw,
                source.as_ref().map_or(ptr::null(), ptr::from_ref),
                &target,
            )
        }
    }

    pub(crate) fn background(&self, source: FRect, target: FRect) {
        if !self.base.is_null() {
            // SAFETY: the screen owner keeps the base texture until return.
            unsafe {
                video::SDL_RenderTexture(self.renderer.as_ptr(), self.base, &source, &target);
            }
        }
    }

    pub(crate) fn color(&self) -> [u8; 4] {
        let mut bytes = [0; 4];
        let [r, g, b, a] = &mut bytes;
        // SAFETY: SDL fills four disjoint local bytes.
        unsafe {
            SDL_GetRenderDrawColor(self.renderer.as_ptr(), r, g, b, a);
        }
        bytes
    }
    pub(crate) fn set_color(&self, [red, green, blue, alpha]: [u8; 4]) {
        // SAFETY: only the current renderer's draw state changes.
        unsafe {
            video::SDL_SetRenderDrawColor(self.renderer.as_ptr(), red, green, blue, alpha);
        }
    }
    pub(crate) fn ink(&self, color: u32) {
        let [_, r, g, b] = color.to_be_bytes();
        self.set_color([r, g, b, 255]);
    }

    pub(crate) fn fill(&self, rect: FRect) {
        // SAFETY: SDL reads this one rectangle synchronously.
        unsafe {
            SDL_RenderFillRect(self.renderer.as_ptr(), &rect);
        }
    }
    pub(crate) fn frame(&self, rect: FRect) {
        // SAFETY: SDL reads this one rectangle synchronously.
        unsafe {
            SDL_RenderRect(self.renderer.as_ptr(), &rect);
        }
    }
    pub(crate) fn spans(&self, areas: &[FRect]) {
        // SAFETY: the count and pointer come from the same borrowed slice.
        unsafe {
            SDL_RenderFillRects(self.renderer.as_ptr(), areas.as_ptr(), areas.len() as i32);
        }
    }
    pub(crate) fn line(&self, left: f32, right: f32, y: f32) {
        // SAFETY: coordinates pass by value to the active renderer.
        unsafe {
            SDL_RenderLine(self.renderer.as_ptr(), left, y, right, y);
        }
    }
    pub(crate) fn shade(&self, color: u32, areas: &[FRect]) {
        let mut old = 0;
        // SAFETY: restore the previous blend mode after tinting. The
        // caller restores the previous color at the end of the paint.
        unsafe {
            if !SDL_GetRenderDrawBlendMode(self.renderer.as_ptr(), &mut old) {
                return;
            }
            let [a, r, g, b] = color.to_be_bytes();
            self.set_color([r, g, b, a]);
            if SDL_SetRenderDrawBlendMode(self.renderer.as_ptr(), BLEND) {
                self.spans(areas)
            }
            SDL_SetRenderDrawBlendMode(self.renderer.as_ptr(), old);
        }
    }
    pub(crate) fn capture(&self, path: &CStr) -> bool {
        // SAFETY: own this readback through a single file write.
        unsafe {
            let image = SDL_RenderReadPixels(self.renderer.as_ptr(), ptr::null());
            if image.is_null() {
                return false;
            }
            let saved = SDL_SaveBMP(image, path.as_ptr());
            video::SDL_DestroySurface(image);
            saved
        }
    }
}
impl Texture {
    /// Upload a borrowed SDL surface on its renderer thread. The texture
    /// keeps its own copy even after the caller releases the surface.
    pub(crate) unsafe fn opaque(
        canvas: &Canvas,
        surface: *mut Surface,
        linear: bool,
    ) -> Option<Self> {
        // SAFETY: the renderer and surface stay valid through this upload.
        let texture = NonNull::new(unsafe {
            video::SDL_CreateTextureFromSurface(canvas.renderer.as_ptr(), surface)
        })?;
        // SAFETY: apply both properties before publishing a replacement.
        unsafe {
            if !video::SDL_SetTextureBlendMode(texture.as_ptr(), 0)
                || !video::SDL_SetTextureScaleMode(texture.as_ptr(), linear.into())
            {
                video::SDL_DestroyTexture(texture.as_ptr());
                return None;
            }
        }
        Some(Self {
            owner: canvas.id(),
            handle: texture.as_ptr().expose_provenance(),
        })
    }

    /// The caller must retire this texture before closing its renderer.
    pub(crate) unsafe fn retire(self) {
        // SAFETY: the unique cache entry owns this live texture.
        unsafe { video::SDL_DestroyTexture(ptr::with_exposed_provenance_mut(self.handle)) }
    }
}
