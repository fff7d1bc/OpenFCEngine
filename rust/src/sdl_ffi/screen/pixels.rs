//! Maintain three textures on the screen renderer. Sharp and CRT use a
//! whole-pixel intermediate, independent of the downsampled side bars.
use super::{Handle, Image, original, player};
use crate::{
    exclusive::State,
    render::{
        classic::STRIDE,
        output::{ORIGINAL, Pixels},
        placement::Area,
        screen::{Layout, Scale},
    },
    sdl_ffi::video::*,
};
use core::ptr;

const LINEAR: i32 = 1;
const NEAREST: i32 = 0;
const STREAMING: i32 = 1;
const TARGET: i32 = 2;
const XRGB8888: u32 = 0x16161804;

#[derive(Default, Clone, Copy)]
struct Layer {
    texture: Handle,
    size: Pixels,
}
// SAFETY: only the SDL thread creates, uses and retires these handles.
unsafe impl Send for Layer {}
static LAYERS: State<[Layer; 3]> = State::new(
    [Layer {
        texture: ptr::null_mut(),
        size: Pixels { w: 0, h: 0 },
    }; 3],
);
#[derive(Clone, Copy)]
enum Kind {
    Picture,
    Blur,
    Sharp,
}
impl Kind {
    fn take(self) -> Layer {
        LAYERS
            .try_with(|layers| core::mem::take(&mut layers[self as usize]))
            .expect("layer in use")
    }
    fn texture(self, renderer: Handle, size: Pixels) -> Option<Handle> {
        let mut layer = self.take();
        if layer.texture.is_null() || layer.size != size {
            let (format, access) = match self {
                Self::Picture => (RGB565, STREAMING),
                _ => (XRGB8888, TARGET),
            };
            // SAFETY: release the old allocation before replacing it on
            // the same renderer. No lock is held while calling SDL.
            unsafe {
                if !layer.texture.is_null() {
                    SDL_DestroyTexture(layer.texture)
                }
                layer.texture = SDL_CreateTexture(renderer, format, access, size.w, size.h);
            }
            layer.size = size;
        }
        LAYERS
            .try_with(|layers| layers[self as usize] = layer)
            .expect("layer in use");
        (!layer.texture.is_null()).then_some(layer.texture)
    }
    fn prepare(
        self,
        renderer: Handle,
        source: Handle,
        size: Pixels,
        filter: i32,
    ) -> Option<Handle> {
        let texture = self.texture(renderer, size)?;
        // SAFETY: these two distinct textures belong to this renderer.
        // Restore the window target even when the draw fails.
        unsafe {
            if !SDL_SetRenderTarget(renderer, texture) {
                return None;
            }
            SDL_SetTextureScaleMode(source, filter);
            let drawn = SDL_RenderTexture(renderer, source, ptr::null(), ptr::null());
            SDL_SetRenderTarget(renderer, ptr::null_mut());
            if !drawn {
                return None;
            }
            SDL_SetTextureScaleMode(texture, LINEAR);
        }
        Some(texture)
    }
}
pub(super) fn release() {
    for name in [Kind::Picture, Kind::Blur, Kind::Sharp] {
        let layer = name.take();
        if !layer.texture.is_null() {
            // SAFETY: take removes the sole owner before renderer shutdown.
            unsafe { SDL_DestroyTexture(layer.texture) }
        }
    }
}

fn target(area: Area) -> FRect {
    FRect {
        x: area.x as f32,
        y: area.y as f32,
        w: area.size.w as f32,
        h: area.size.h as f32,
    }
}
fn scanlines(renderer: Handle, layout: Layout) {
    // SAFETY: each stripe rectangle lives through the fill.
    unsafe {
        SDL_SetRenderDrawBlendMode(renderer, 1);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 96);
        for row in 0..layout.source.h {
            SDL_RenderFillRect(renderer, &target(layout.stripe(row)));
        }
        SDL_SetRenderDrawBlendMode(renderer, 0);
    }
}

pub(super) fn draw(
    renderer: Handle,
    mut image: Image,
    layout: Layout,
    output: Pixels,
    scale: Scale,
    bars: bool,
    inset: impl FnOnce(Rect),
) {
    let Some(source) = Kind::Picture.texture(renderer, image.size) else {
        return;
    };
    let classic = image.size == ORIGINAL;
    if classic && player().has_picture() && original() {
        let adjusted = player().picture();
        if !adjusted.is_null() {
            image.data = adjusted;
            image.pitch = STRIDE as i32;
        }
    }
    // SAFETY: the display owns the published RGB565 rows until rebinding.
    // SDL copies them synchronously. All target textures live until close.
    unsafe {
        SDL_UpdateTexture(source, ptr::null(), image.data.cast(), image.pitch);
        SDL_RenderClear(renderer);
        let v = layout.destination;
        if bars
            && (v.size.w < output.w || v.size.h < output.h)
            && let Some(blur) =
                Kind::Blur.prepare(renderer, source, Pixels { w: 24, h: 15 }, LINEAR)
        {
            SDL_SetTextureColorMod(blur, 90, 90, 90);
            SDL_RenderTexture(renderer, blur, ptr::null(), ptr::null());
        }
        let factor = layout.prescale;
        let scaled = if factor > 0 {
            let size = Pixels {
                w: image.size.w * factor,
                h: image.size.h * factor,
            };
            Kind::Sharp.prepare(renderer, source, size, NEAREST)
        } else {
            None
        };
        let texture = scaled.unwrap_or_else(|| {
            SDL_SetTextureScaleMode(
                source,
                if scale == Scale::Smooth {
                    LINEAR
                } else {
                    NEAREST
                },
            );
            source
        });
        SDL_RenderTexture(renderer, texture, ptr::null(), &target(v));
        if scale == Scale::Crt && v.size.h / 2 >= image.size.h {
            scanlines(renderer, layout)
        }
        if classic {
            let rect = Rect {
                x: v.x,
                y: v.y,
                w: v.size.w,
                h: v.size.h,
            };
            let handled = player().modal(renderer, source, &rect, output.w, output.h);
            if !handled {
                if let Some(paint) = player().paint {
                    paint(renderer, source, &rect, output.w, output.h);
                }
                inset(rect);
            }
        }
    }
}
