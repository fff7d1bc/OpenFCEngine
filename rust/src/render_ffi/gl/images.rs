//! Only preparation and held comparisons reconstruct colour sheets.
//! A live draw can refresh indices and palettes, never generate new art.
use super::{api::*, state::UNITS};
use crate::{
    render::{
        atlas::{
            Page, SHEETS, SIDE,
            scale::{Art, factor},
        },
        camera::{TEXTURES, Texture, View},
        decoder::Stats,
    },
    render_ffi::pages,
};
use alloc::vec::Vec;
use core::{ffi::c_void, ptr};

pub(super) type Enlarger = fn(&mut [u16], Art<'_>, i32) -> bool;

#[derive(Clone, Copy, Default)]
struct Colour {
    name: u32,
    serial: u64,
    mode: i32,
}
#[derive(Clone, Copy, Default)]
struct Indexed {
    indices: u32,
    palette: u32,
    revision: u64,
}

pub(super) struct Images {
    pub standby: [u32; UNITS],
    indexed: [[Indexed; TEXTURES]; 2],
    sheets: [[Colour; SHEETS]; 2],
    max_size: i32,
    enlarge: Option<Enlarger>,
}

impl Api {
    pub(super) fn parameters(&self) {
        // SAFETY: the caller has bound a 2D texture in this context.
        unsafe {
            for parameter in [MIN_FILTER, MAG_FILTER] {
                (self.tex_parameter)(TEXTURE_2D, parameter, NEAREST as i32);
            }
            for parameter in [WRAP_S, WRAP_T] {
                (self.tex_parameter)(TEXTURE_2D, parameter, CLAMP as i32);
            }
        }
    }

    pub(super) fn bind_unit(&self, unit: u32, texture: u32) {
        // SAFETY: units zero through two belong to the indexed program.
        unsafe {
            (self.active_texture)(TEXTURE0 + unit);
            (self.bind_texture)(TEXTURE_2D, texture);
        }
    }

    unsafe fn upload(&self, name: &mut u32, unit: u32, size: [i32; 2], pixels: *const c_void) {
        let (format, kind) = if unit == 0 {
            (R8UI, UNSIGNED_BYTE)
        } else {
            (R16UI, UNSIGNED_SHORT)
        };
        // SAFETY: callers supply the matching integer square or palette.
        // A null input only allocates a standby image.
        unsafe {
            if *name == 0 {
                (self.gen_textures)(1, name);
            }
            self.bind_unit(unit, *name);
            self.parameters();
            (self.tex_image_2d)(
                TEXTURE_2D,
                0,
                format as i32,
                size[0],
                size[1],
                0,
                RED_INTEGER,
                kind,
                pixels,
            );
        }
    }
}

impl Images {
    pub fn new(max_size: i32, enlarge: Option<Enlarger>) -> Self {
        Self {
            standby: [0; UNITS],
            indexed: [[Indexed::default(); TEXTURES]; 2],
            sheets: [[Colour::default(); SHEETS]; 2],
            max_size,
            enlarge,
        }
    }

    pub fn initialize(&mut self, g: &Api) -> bool {
        // SAFETY: these names remain owned by this renderer until shutdown.
        unsafe {
            (g.active_texture)(TEXTURE0);
            (g.gen_textures)(UNITS as i32, self.standby.as_mut_ptr());
            for (i, &name) in self.standby.iter().enumerate() {
                if name == 0 {
                    return false;
                }
                let (format, kind) = if i == 0 {
                    (R8UI, UNSIGNED_BYTE)
                } else {
                    (R16UI, UNSIGNED_SHORT)
                };
                let height = if i == 2 { 3 } else { 4 };
                (g.bind_texture)(TEXTURE_2D, name);
                g.parameters();
                (g.tex_image_2d)(
                    TEXTURE_2D,
                    0,
                    format as i32,
                    4,
                    height,
                    0,
                    RED_INTEGER,
                    kind,
                    ptr::null(),
                );
            }
            (g.get_error)() == 0
        }
    }

    pub fn reset(&mut self, g: &Api) {
        for (pages, sheets) in self.indexed.iter_mut().zip(&mut self.sheets) {
            for page in pages {
                let old = core::mem::take(page);
                for name in [old.indices, old.palette] {
                    // SAFETY: each live texture has a single owning slot.
                    if name != 0 {
                        unsafe { (g.delete_textures)(1, &name) }
                    }
                }
            }
            for art in sheets {
                let old = core::mem::take(art);
                // SAFETY: split and primary colour images use separate names.
                if old.name != 0 {
                    unsafe { (g.delete_textures)(1, &old.name) }
                }
            }
        }
    }

    pub fn invalidate(&mut self) {
        for page in self.indexed.iter_mut().flatten() {
            page.revision = 0;
        }
    }

    pub fn indexed(&self, g: &Api, left: bool, page: Option<&Texture>) {
        let pair = page.map_or([self.standby[0], self.standby[1]], |t| {
            let p = self.indexed[usize::from(left)][t.slot as usize];
            [p.indices, p.palette]
        });
        g.bind_unit(0, pair[0]);
        g.bind_unit(1, pair[1]);
    }

    pub fn initial_art(&self, mode: i32) -> u32 {
        self.sheets[0]
            .iter()
            .find(|art| art.mode == mode && art.name != 0)
            .map_or(self.standby[1 + usize::from(factor(mode) > 1)], |art| {
                art.name
            })
    }

    pub fn prepared(&self, t: &Texture, mode: i32) -> Option<u32> {
        // Rewind can retain the identity but omit the original colours.
        self.sheets
            .iter()
            .filter_map(|s| s.get(t.sheet as usize))
            .find(|a| a.name != 0 && t.matches(a.serial, a.mode, mode))
            .map(|a| a.name)
    }

    pub fn refresh(&mut self, g: &Api, left: bool, v: &View<'_>, s: &mut Stats) {
        let pages = &mut self.indexed[usize::from(left)];
        for t in v.textures {
            let page = &mut pages[t.slot as usize];
            s.textures += 1;
            if page.revision == t.revision {
                continue;
            }
            // SAFETY: a completed camera supplies the full byte square
            // and the declared number of 256-colour rows through this draw.
            unsafe {
                g.upload(&mut page.indices, 0, [SIDE as i32; 2], t.indices.cast());
                g.upload(
                    &mut page.palette,
                    1,
                    [SIDE as i32, t.rows as i32],
                    t.palette.cast(),
                );
            }
            page.revision = t.revision;
            s.uploads += 1;
        }
    }

    pub unsafe fn prepare(&mut self, g: &Api, mode: i32, pages: &[Page; SHEETS], s: &mut Stats) {
        if factor(mode) == 0 {
            return;
        }
        g.scoped(|| {
            g.unpack_tightly();
            // SAFETY: the preparation call owns the current GL context.
            if unsafe { (g.get_error)() } != 0 {
                s.art_failures += 1;
                return;
            }
            for (i, p) in pages.iter().enumerate() {
                if p.serial == 0 {
                    continue;
                }
                // SAFETY: the owner lends these pages until prepare returns.
                let Some(art) = (unsafe { pages::page(p) }) else {
                    s.art_failures += 1;
                    continue;
                };
                self.prepare_one(g, [0, i], mode, p.serial, art, s);
            }
        });
    }

    pub fn preview(
        &mut self,
        g: &Api,
        v: &View<'_>,
        main: Option<&View<'_>>,
        mode: i32,
        s: &mut Stats,
    ) {
        if mode == 0 {
            return;
        }
        for t in v.textures {
            if t.in_world == 0 {
                continue;
            }
            // SAFETY: only complete live cameras expose a source pointer.
            let Some(art) = (unsafe { pages::original(t) }) else {
                continue;
            };
            let split = main.is_some_and(|other| other.distinct(t));
            self.prepare_one(
                g,
                [usize::from(split), t.sheet as usize],
                mode,
                t.serial,
                art,
                s,
            );
        }
    }

    fn prepare_one(
        &mut self,
        g: &Api,
        [bank, i]: [usize; 2],
        mode: i32,
        serial: u64,
        art: Art<'_>,
        s: &mut Stats,
    ) {
        let page = &mut self.sheets[bank][i];
        if page.serial != serial {
            page.serial = serial;
            page.mode = 0;
        }
        let scale = factor(mode);
        if scale == 0 || page.mode == mode || page.mode == -mode {
            return;
        }
        // A failed optional allocation must not retry on every frame.
        page.mode = -mode;
        let width = SIDE * scale;
        let height = width + if scale > 1 { SIDE / scale } else { 0 };
        if height > self.max_size as usize {
            s.art_failures += 1;
            return;
        }
        let count = width * height;
        let mut enlarged = Vec::new();
        let image = if scale == 1 {
            art.source.as_ptr()
        } else {
            if enlarged.try_reserve_exact(count).is_err() {
                s.art_failures += 1;
                return;
            }
            enlarged.resize(count, 0);
            let (square, border) = enlarged.split_at_mut(width * width);
            if let Some(enlarge) = self.enlarge {
                enlarge(square, art, mode);
            } else {
                art.enlarge(square, mode);
            }
            // The original page follows the square for boundary samples.
            border.copy_from_slice(art.source);
            enlarged.as_ptr()
        };
        // SAFETY: the buffer covers width*height words through the upload.
        unsafe {
            g.upload(
                &mut page.name,
                2,
                [width as i32, height as i32],
                image.cast(),
            );
            if (g.get_error)() != 0 || page.name == 0 {
                if page.name != 0 {
                    (g.delete_textures)(1, &page.name);
                }
                page.name = 0;
                s.art_failures += 1;
                return;
            }
        }
        page.mode = mode;
        s.art_uploads += 1;
        s.art_bytes += (count * 2) as u32;
    }
}
