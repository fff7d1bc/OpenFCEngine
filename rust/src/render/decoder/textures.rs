//! Per-camera page cache. The source format, address and resolved bank
//! stay fixed for a slot. The original bitmap has an independent serial.
use super::{
    INDEXED, PACKED, Packet, Result, Source, Stats, Texture, filled, packet, reserve, word,
};
use crate::{stream::portrait, terrain::level::SHEETS};
use alloc::vec::Vec;

use crate::render::atlas::{self, PIXELS, SHEETS as ORIGINALS, SIDE};
use crate::render::camera::TEXTURES;
const ROW: u32 = atlas::ROW as u32;
const BANK: u32 = atlas::ROWS as u32;

#[derive(Default)]
struct Original {
    source: Vec<u16>,
    serial: u64,
    unavailable: bool,
}
impl Original {
    fn snapshot(
        &mut self,
        source: &impl Source,
        page: &mut Texture,
        slot: u8,
        key: Key,
        bytes: (&[u8], &[u8]),
    ) {
        if self.unavailable {
            return;
        }
        if self.source.is_empty() {
            let Some(data) = filled(PIXELS) else {
                self.unavailable = true;
                return;
            };
            self.source = data;
        }
        let serial = source.original(
            slot.into(),
            key.pixels,
            bytes.0,
            bytes.1,
            self.serial,
            &mut self.source,
        );
        if serial != 0 {
            self.serial = serial;
            page.sheet = slot.into();
            page.serial = serial;
            page.original = self.source.as_ptr();
        }
    }
}

#[derive(Clone, Copy, PartialEq)]
struct Key {
    pixels: u32,
    palette: u32,
    rows: u32,
    format: u8,
    bytes: usize,
}
impl Key {
    // A single row address is insufficient evidence of the full 64-row
    // lighting bank. Check both source fields in its original Cbmp header.
    fn resolve(
        source: &impl Source,
        image: u32,
        p: &Packet,
        stats: &mut Stats,
    ) -> Result<(Self, f32)> {
        let pixels = word(&p.bytes, packet::PIXELS as usize);
        let palette = word(&p.bytes, packet::PALETTE as usize);
        let format = p.format();
        if !matches!(format, PACKED | INDEXED) {
            return Err(stats.refuse(pixels, format_args!("unsupported texture format {format}")));
        }
        let slot = p.bytes[packet::SLOT as usize];
        let rows = portrait::page_rows(image, palette, pixels, p.command(), format, slot, || {
            let record = source.read::<{ portrait::RESOURCE + 4 }>(image)?;
            Some([word(&record, 0), word(&record, portrait::RESOURCE)])
        })
        .ok_or_else(|| stats.refuse(pixels, "invalid radio texture"))?;
        let bytes = if rows != 0 {
            rows as usize * SIDE
        } else if format == PACKED {
            PIXELS / 2
        } else {
            PIXELS
        };
        let key = Self {
            pixels,
            palette,
            rows: 1,
            format,
            bytes,
        };
        let slots = source.read::<56>(SHEETS);
        if bytes == PIXELS
            && slot < 14
            && let Some(slots) = slots
        {
            let address = word(&slots, usize::from(slot) * 4);
            if let Some(bank) = source.read::<64>(address) {
                let base = word(&bank, 48);
                if word(&bank, 40) == address.wrapping_add(64)
                    && base == address.wrapping_add(0x10040)
                    && pixels == address.wrapping_add(64)
                    && palette >= base
                    && palette < base.wrapping_add(BANK * ROW)
                    && (palette - base).is_multiple_of(ROW)
                {
                    return Ok((
                        Self {
                            palette: base,
                            rows: BANK,
                            ..key
                        },
                        ((palette - base) / ROW) as f32,
                    ));
                }
            }
        }
        if matches!(p.style(), 0x20 | 0x40) {
            return Err(stats.refuse(pixels, "unresolved multirow palette"));
        }
        Ok((key, 0.))
    }
}
struct Entry {
    key: Key,
    indices: Vec<u8>,
    colors: Vec<u16>,
    revision: u64,
    position: Option<u32>,
}
impl Entry {
    fn new(key: Key) -> Option<Self> {
        // Keep the packed bytes behind the expanded page for comparison.
        let extra = if key.format == PACKED { PIXELS / 2 } else { 0 };
        Some(Self {
            key,
            indices: filled(PIXELS + extra)?,
            colors: filled(key.rows as usize * SIDE)?,
            revision: 0,
            position: None,
        })
    }
    fn refresh(&mut self, (indices, palette): (&[u8], &[u8]), stats: &mut Stats) {
        let packed = self.key.format == PACKED;
        let start = if packed { PIXELS } else { 0 };
        let source = &mut self.indices[start..start + indices.len()];
        let colours = palette
            .as_chunks::<2>()
            .0
            .iter()
            .copied()
            .map(u16::from_le_bytes);
        if self.revision != 0
            && source == indices
            && self.colors[..palette.len() / 2]
                .iter()
                .copied()
                .eq(colours.clone())
        {
            stats.cache_hits += 1;
            return;
        }
        source.copy_from_slice(indices);
        if packed {
            for (dst, &b) in self.indices[..PIXELS]
                .as_chunks_mut::<2>()
                .0
                .iter_mut()
                .zip(indices)
            {
                *dst = [b >> 4, b & 15];
            }
        } else if indices.len() == portrait::FRAME as usize {
            // Duplicate both filtering neighbours, including the row that
            // wraps to the top edge of the twelve-row portrait.
            let n = indices.len();
            self.indices[n..n + SIDE].copy_from_slice(&indices[n - SIDE..]);
            self.indices[PIXELS - SIDE..].copy_from_slice(&indices[..SIDE]);
        }
        for (dst, c) in self.colors.iter_mut().zip(colours) {
            *dst = c;
        }
        self.revision = self.revision.wrapping_add(1);
    }
}
pub(super) struct Pages {
    pub active: Vec<Texture>,
    cache: Vec<Entry>,
    originals: [Original; ORIGINALS],
}
impl Pages {
    pub fn new() -> Option<Self> {
        Some(Self {
            active: reserve(TEXTURES)?,
            cache: reserve(TEXTURES)?,
            originals: Default::default(),
        })
    }
    pub fn reset(&mut self) {
        self.active.clear();
        self.cache.clear();
        self.originals = Default::default();
    }
    pub fn begin(&mut self) {
        self.active.clear();
        for entry in &mut self.cache {
            entry.position = None;
        }
    }
    pub fn indices(&self, texture: u32) -> &[u8] {
        &self.cache[self.active[texture as usize].slot as usize].indices[..PIXELS]
    }
    pub fn texture_for(
        &mut self,
        source: &impl Source,
        image: u32,
        p: &Packet,
        stats: &mut Stats,
    ) -> Result<(u32, f32)> {
        let (key, base) = Key::resolve(source, image, p, stats)?;
        let slot = self
            .cache
            .iter()
            .position(|t| t.key == key)
            .unwrap_or(self.cache.len());
        if let Some(index) = self.cache.get(slot).and_then(|entry| entry.position) {
            stats.cache_hits += 1;
            return Ok((index, base));
        }
        let palette_bytes = if key.format == PACKED {
            32
        } else {
            (key.rows * ROW) as usize
        };
        let bytes = source
            .page((key.pixels, key.bytes), (key.palette, palette_bytes))
            .map_err(|address| stats.refuse(address, "unreadable texture/palette"))?;
        if slot == TEXTURES {
            return Err(stats.refuse(key.pixels, "texture cache capacity"));
        }
        if slot == self.cache.len() {
            self.cache.push(
                Entry::new(key).ok_or_else(|| stats.refuse(key.pixels, "texture allocation"))?,
            );
        }
        let entry = &mut self.cache[slot];
        entry.refresh(bytes, stats);
        let index = self.active.len() as u32;
        let mut page = Texture {
            slot: slot as u32,
            indices: entry.indices.as_ptr(),
            palette: entry.colors.as_ptr(),
            format: key.format.into(),
            rows: key.rows,
            revision: entry.revision,
            ..Texture::default()
        };
        let sheet = p.bytes[packet::SLOT as usize];
        if source.originals()
            && key.rows == BANK
            && let Some(art) = self.originals.get_mut(usize::from(sheet))
        {
            art.snapshot(source, &mut page, sheet, key, bytes);
        }
        self.active.push(page);
        entry.position = Some(index);
        Ok((index, base))
    }
}
