//! Two independent GPU caches. Indexed pages change during play. The
//! larger true-colour sheets can only be reconstructed at mission setup
//! or in response to an explicit paused comparison.
use super::*;
use crate::{
    render::atlas::{
        self, Page, SHEETS,
        scale::{Art, factor},
    },
    render_ffi::pages,
};
use alloc::vec::Vec;

#[derive(Default)]
pub(super) struct Indexed {
    pub indices: Texture,
    pub palette: Texture,
    rows: u32,
    pub revision: u64,
}
impl Indexed {
    fn upload(
        &mut self,
        device: Handle,
        pass: Handle,
        t: &Decoded,
        stats: &mut Stats,
    ) -> Option<()> {
        stats.textures = stats.textures.wrapping_add(1);
        if self.revision == t.revision && self.revision != 0 {
            return Some(());
        }
        if !matches!(t.rows, 1 | 64)
            || t.indices.is_null()
            || t.palette.is_null()
            || !t.palette.is_aligned()
        {
            return None;
        }
        if self.indices.handle.is_null() {
            self.indices = Texture::new(device, INDEX, 256, 256, false)?
        }
        if self.rows != t.rows {
            self.palette = Texture::default()
        }
        self.rows = t.rows;
        if self.palette.handle.is_null() {
            self.palette = Texture::new(device, PALETTE, 256, t.rows, false)?
        }
        // SAFETY: active camera snapshots own a full 256-square index
        // image and the checked number of 256-word palette rows.
        unsafe {
            self.indices.write(
                pass,
                slice::from_raw_parts(t.indices, atlas::PIXELS),
                256,
                256,
            )?;
            self.palette.write(
                pass,
                slice::from_raw_parts(t.palette, 256 * t.rows as usize),
                256,
                t.rows,
            )?;
        }
        self.revision = t.revision;
        stats.uploads = stats.uploads.wrapping_add(1);
        Some(())
    }
}

pub(super) struct Bank {
    pub pages: [Indexed; TEXTURES],
    pub vertices: Vertices,
}
impl Default for Bank {
    fn default() -> Self {
        Self {
            pages: core::array::from_fn(|_| Indexed::default()),
            vertices: Vertices::default(),
        }
    }
}
impl Bank {
    pub fn upload(
        &mut self,
        device: Handle,
        copy: Handle,
        v: &View<'_>,
        stats: &mut Stats,
    ) -> Option<()> {
        self.vertices.upload(device, copy, v.vertices)?;
        for texture in v.textures {
            self.pages
                .get_mut(texture.slot as usize)?
                .upload(device, copy, texture, stats)?;
        }
        Some(())
    }
}

#[derive(Default)]
struct Sheet {
    texture: Texture,
    serial: u64,
    mode: i32,
}

#[cfg(feature = "module-tests")]
fn enlarge(out: &mut [u16], art: Art<'_>, mode: i32) {
    unsafe extern "C" {
        fn fc_texture_cache_enlarge(
            out: *mut u16,
            source: *const u16,
            indices: *const u8,
            neutral: *const u8,
            mode: i32,
        ) -> i32;
    }
    // SAFETY: the desktop GPU fixture traps unexpected reconstruction.
    unsafe {
        fc_texture_cache_enlarge(
            out.as_mut_ptr(),
            art.source.as_ptr(),
            art.indices.as_ptr(),
            art.neutral.as_ptr(),
            mode,
        );
    }
}
#[cfg(not(feature = "module-tests"))]
fn enlarge(out: &mut [u16], art: Art<'_>, mode: i32) {
    // The return value reports a cache hit. Both paths fill the output.
    crate::render_ffi::texture::enlarge(out, art, mode);
}

impl Sheet {
    fn prepare(
        &mut self,
        device: Handle,
        copy: Handle,
        serial: u64,
        mode: i32,
        art: Option<Art<'_>>,
        stats: &mut Stats,
    ) {
        if serial == 0 || (serial == self.serial && mode == self.mode) {
            return;
        }
        let scale = factor(mode);
        if scale == 0 {
            return;
        }
        let uploaded = art.and_then(|art| self.replace(device, copy, art, scale, mode));
        if let Some(bytes) = uploaded {
            self.serial = serial;
            self.mode = mode;
            stats.art_uploads = stats.art_uploads.wrapping_add(1);
            stats.art_bytes = stats.art_bytes.wrapping_add(bytes);
        } else {
            stats.art_failures = stats.art_failures.wrapping_add(1)
        }
    }
    fn replace(
        &mut self,
        device: Handle,
        copy: Handle,
        art: Art<'_>,
        scale: usize,
        mode: i32,
    ) -> Option<u32> {
        let w = 256 * scale;
        let h = w + if scale > 1 { 256 / scale } else { 0 };
        let mut enlarged = Vec::new();
        // Border samples can land in a neighbouring cell. The shader
        // falls back to original colours packed just below the square.
        let pixels = if scale == 1 {
            art.source.as_slice()
        } else {
            enlarged.try_reserve_exact(w * h).ok()?;
            enlarged.resize(w * w, 0);
            enlarge(&mut enlarged, art, mode);
            enlarged.extend_from_slice(art.source);
            &enlarged
        };
        let texture = Texture::new(device, PALETTE, w as u32, h as u32, false)?;
        texture.write(copy, pixels, w as u32, h as u32)?;
        self.texture = texture;
        Some((w * h * 2) as u32)
    }
}

#[derive(Default)]
pub(super) struct Sheets {
    shared: [Sheet; SHEETS],
    left: [Sheet; SHEETS],
}
impl Sheets {
    pub fn find(&self, page: &Decoded, mode: i32) -> Option<Handle> {
        let slot = page.sheet as usize;
        [self.shared.get(slot)?, self.left.get(slot)?]
            .into_iter()
            .find(|entry| page.matches(entry.serial, entry.mode, mode))
            .map(|entry| entry.texture.handle)
    }
    pub fn invalidate(&mut self) {
        for entry in self.shared.iter_mut().chain(&mut self.left) {
            entry.serial = 0
        }
    }
    pub fn preview(
        &mut self,
        device: Handle,
        copy: Handle,
        view: &Pass<'_>,
        other: Option<&View<'_>>,
        stats: &mut Stats,
    ) {
        let mode = view.format.texture_mode;
        if mode == 0 {
            return;
        }
        for t in view.view.textures {
            if t.in_world == 0 || t.original.is_null() {
                continue;
            }
            let bank = if other.is_some_and(|right| right.distinct(t)) {
                &mut self.left
            } else {
                &mut self.shared
            };
            if let Some(entry) = bank.get_mut(t.sheet as usize) {
                // SAFETY: the decoder retains both snapshots during preview.
                entry.prepare(
                    device,
                    copy,
                    t.serial,
                    mode,
                    unsafe { pages::original(t) },
                    stats,
                );
            } else {
                stats.art_failures = stats.art_failures.wrapping_add(1)
            }
        }
    }
}

pub(super) unsafe extern "C" fn prepare(
    state: Handle,
    mode: i32,
    pages: *const Page,
    out: *mut Stats,
) {
    // SAFETY: setup runs on the render thread with a complete page table
    // and a distinct output. The cache keeps only device-owned textures.
    let (render, pages, stats) = unsafe {
        (
            &mut *state.cast::<Renderer>(),
            slice::from_raw_parts(pages, SHEETS),
            &mut *out,
        )
    };
    *stats = Stats::default();
    if factor(mode) == 0 {
        return;
    }
    let Some(command) = Command::acquire(render.device) else {
        stats.art_failures = 1;
        return;
    };
    unsafe {
        let copy = SDL_BeginGPUCopyPass(command.handle);
        for (entry, p) in render.sheets.shared.iter_mut().zip(pages) {
            entry.prepare(render.device, copy, p.serial, mode, pages::page(p), stats);
        }
        SDL_EndGPUCopyPass(copy);
    }
    if command.submit().is_none() {
        render.invalidate();
        stats.art_failures = stats.art_failures.wrapping_add(1);
    }
}
