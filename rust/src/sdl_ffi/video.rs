//! SDL 3 video types shared by the presenter and the menu. Objects stay
//! on the thread that owns the renderer. The caller destroys every surface
//! or texture returned by a successful Create operation.
use core::ffi::c_char;
use core::ffi::c_void;

// Request native backing pixels. SDL window coordinates may still be
// logical points (Cocoa, Wayland) or physical pixels (Windows, X11).
pub(crate) const SDL_WINDOW_HIGH_PIXEL_DENSITY: u64 = 0x2000;

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub(crate) struct Rect {
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
}

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub(crate) struct FRect {
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub h: f32,
}

#[repr(C)]
pub(crate) struct Surface {
    pub flags: u32,
    pub format: u32,
    pub w: i32,
    pub h: i32,
    pub pitch: i32,
    pub pixels: *mut c_void,
    refcount: i32,
    reserved: *mut c_void,
}

pub(crate) const RGB565: u32 = 0x15151002;
#[cfg(target_endian = "little")]
pub(crate) const RGBA32: u32 = 0x16762004;
#[cfg(target_endian = "big")]
pub(crate) const RGBA32: u32 = 0x16462004;

unsafe extern "C" {
    pub(crate) fn SDL_StartTextInput(window: *mut c_void) -> bool;
    pub(crate) fn SDL_StopTextInput(window: *mut c_void) -> bool;
    pub(crate) fn SDL_TextInputActive(window: *mut c_void) -> bool;
    pub(crate) fn SDL_GetRenderTarget(renderer: *mut c_void) -> *mut c_void;
    pub(crate) fn SDL_ConvertSurface(image: *mut Surface, format: u32) -> *mut Surface;
    pub(crate) fn SDL_GetError() -> *const c_char;
    pub(crate) fn SDL_SetError(fmt: *const c_char, ...) -> bool;
    pub(crate) fn SDL_CreateSurface(w: i32, h: i32, format: u32) -> *mut Surface;
    pub(crate) fn SDL_DestroySurface(surface: *mut Surface);
    pub(crate) fn SDL_GetRenderer(window: *mut c_void) -> *mut c_void;
    pub(crate) fn SDL_GetRendererName(renderer: *mut c_void) -> *const c_char;
    pub(crate) fn SDL_CreateTextureFromSurface(
        renderer: *mut c_void,
        surface: *mut Surface,
    ) -> *mut c_void;
    pub(crate) fn SDL_SetTextureScaleMode(texture: *mut c_void, mode: i32) -> bool;
    pub(crate) fn SDL_SetTextureBlendMode(texture: *mut c_void, mode: u32) -> bool;
    pub(crate) fn SDL_SetRenderDrawColor(renderer: *mut c_void, r: u8, g: u8, b: u8, a: u8)
    -> bool;
    pub(crate) fn SDL_DestroyTexture(texture: *mut c_void);
    pub(crate) fn SDL_RenderTexture(
        renderer: *mut c_void,
        texture: *mut c_void,
        source: *const FRect,
        target: *const FRect,
    ) -> bool;
}

#[repr(C)]
pub(crate) struct DisplayMode {
    pub display: u32,
    pub format: u32,
    pub w: i32,
    pub h: i32,
    pub density: f32,
    pub refresh: f32,
    pub numerator: i32,
    pub denominator: i32,
    internal: *mut c_void,
}

unsafe extern "C" {
    pub(crate) fn SDL_GetDisplayForWindow(window: *mut c_void) -> u32;
    pub(crate) fn SDL_GetWindowFlags(window: *mut c_void) -> u64;
    pub(crate) fn SDL_GetCurrentVideoDriver() -> *const c_char;
    pub(crate) fn SDL_GetDisplays(count: *mut i32) -> *mut u32;
    pub(crate) fn SDL_SyncWindow(window: *mut c_void) -> bool;
    pub(crate) fn SDL_GetCurrentDisplayMode(display: u32) -> *const DisplayMode;
    pub(crate) fn SDL_GetWindowID(window: *mut c_void) -> u32;
    pub(crate) fn SDL_GetWindowSize(window: *mut c_void, w: *mut i32, h: *mut i32) -> bool;
    pub(crate) fn SDL_GetWindowSizeInPixels(window: *mut c_void, w: *mut i32, h: *mut i32) -> bool;
    pub(crate) fn SDL_GetDesktopDisplayMode(display: u32) -> *const DisplayMode;
    pub(crate) fn SDL_GetTicksNS() -> u64;
}

unsafe extern "C" {
    pub(crate) fn SDL_SetTextureColorMod(texture: *mut c_void, r: u8, g: u8, b: u8) -> bool;
    pub(crate) fn SDL_SetRenderDrawBlendMode(renderer: *mut c_void, mode: u32) -> bool;
    pub(crate) fn SDL_RenderFillRect(renderer: *mut c_void, area: *const FRect) -> bool;
    pub(crate) fn SDL_GetHint(key: *const c_char) -> *const c_char;
    pub(crate) fn SDL_SetHint(name: *const c_char, value: *const c_char) -> bool;
    pub(crate) fn SDL_GetHintBoolean(name: *const c_char, fallback: bool) -> bool;
    pub(crate) fn SDL_GetPrimaryDisplay() -> u32;
    pub(crate) fn SDL_GetCurrentThreadID() -> u64;
    pub(crate) fn SDL_SetWindowFullscreen(window: *mut c_void, fullscreen: bool) -> bool;
    pub(crate) fn SDL_CreateTexture(
        renderer: *mut c_void,
        format: u32,
        access: i32,
        w: i32,
        h: i32,
    ) -> *mut c_void;
    pub(crate) fn SDL_UpdateTexture(
        texture: *mut c_void,
        rect: *const Rect,
        pixels: *const c_void,
        pitch: i32,
    ) -> bool;
    pub(crate) fn SDL_SetRenderTarget(renderer: *mut c_void, texture: *mut c_void) -> bool;
    #[cfg(not(feature = "module-tests"))]
    pub(crate) fn SDL_GetRenderOutputSize(
        renderer: *mut c_void,
        width: *mut i32,
        height: *mut i32,
    ) -> bool;
    pub(crate) fn SDL_GetCurrentRenderOutputSize(
        renderer: *mut c_void,
        width: *mut i32,
        height: *mut i32,
    ) -> bool;
    pub(crate) fn SDL_RenderClear(renderer: *mut c_void) -> bool;
    pub(crate) fn SDL_RenderPresent(renderer: *mut c_void) -> bool;
    pub(crate) fn SDL_RenderTextureRotated(
        renderer: *mut c_void,
        texture: *mut c_void,
        source: *const FRect,
        target: *const FRect,
        angle: f64,
        center: *const [f32; 2],
        flip: i32,
    ) -> bool;
    pub(crate) fn SDL_CreateSurfaceFrom(
        width: i32,
        height: i32,
        format: u32,
        pixels: *mut c_void,
        pitch: i32,
    ) -> *mut Surface;
}
