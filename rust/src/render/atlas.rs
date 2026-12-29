//! Preserve the original PC colours while the mission bitmap still
//! exists. The installed software indices remain authoritative for
//! coverage, palette selection and half-blend markers.
use crate::{records::Records, terrain::level};
use alloc::vec::Vec;

mod bitmap;
pub mod cache;
pub mod scale;
pub use bitmap::{Upload, install};
pub use scale::{PIXELS, ROW, SIDE};
#[cfg(test)]
mod tests;

pub const SHEETS: usize = ((level::POINTS - level::SHEETS) / 4) as usize;
pub const ROWS: usize = 64;
pub const HEADER: usize = 64;
pub const PALETTE: usize = ROWS * ROW;
pub const BANK: usize = HEADER + PIXELS + PALETTE;
pub const NEUTRAL: usize = 32 * ROW;

/// Borrowed by a single synchronous preparation call on the game thread.
#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Page {
    pub serial: u64,
    pub source: *const u16,
    pub indices: *const u8,
    pub neutral: *const u8,
}

struct Sheet {
    serial: u64,
    pixels: u32,
    source: Vec<u16>,
    installed: Vec<u8>,
}
impl Sheet {
    const fn new() -> Self {
        Self {
            serial: 0,
            pixels: 0,
            source: Vec::new(),
            installed: Vec::new(),
        }
    }
    fn page(&self) -> Page {
        if self.serial == 0 {
            return Page::default();
        }
        Page {
            serial: self.serial,
            source: self.source.as_ptr(),
            indices: self.installed.as_ptr(),
            neutral: self.installed[PIXELS + NEUTRAL..].as_ptr(),
        }
    }
    fn copy(&mut self, source: &[u8], image: &[u8]) -> Option<()> {
        // Keep the buffers across mission resets, like the page slots.
        // On allocation failure this slot still has its indexed image.
        self.source
            .try_reserve_exact(PIXELS - self.source.len())
            .ok()?;
        self.installed
            .try_reserve_exact(PIXELS + PALETTE - self.installed.len())
            .ok()?;
        self.source.clear();
        self.installed.clear();
        self.source.extend(
            source
                .as_chunks::<2>()
                .0
                .iter()
                .copied()
                .map(u16::from_le_bytes),
        );
        self.installed.extend_from_slice(&image[HEADER..]);
        Some(())
    }
}
pub struct Atlas {
    enabled: bool,
    serial: u64,
    sheets: [Sheet; SHEETS],
}
impl Atlas {
    pub const fn new() -> Self {
        Self {
            enabled: true,
            serial: 0,
            sheets: [const { Sheet::new() }; SHEETS],
        }
    }
    pub fn reset(&mut self) {
        for s in &mut self.sheets {
            s.serial = 0;
        }
    }
    pub fn enable(&mut self, enabled: bool) {
        self.enabled = enabled;
        if !enabled {
            self.reset();
        }
    }
    pub fn forget(&mut self, slot: u32) -> bool {
        let Some(s) = self.sheets.get_mut(slot as usize) else {
            return false;
        };
        s.serial = 0;
        self.enabled
    }
    pub fn pages(&self) -> [Page; SHEETS] {
        self.sheets.each_ref().map(Sheet::page)
    }
    pub fn capture(&mut self, upload: Upload, image: &[u8], data: &[u8]) {
        let Some(s) = self.sheets.get_mut(upload.slot as usize) else {
            return;
        };
        if !self.enabled {
            return;
        }
        s.serial = 0;
        let Some(source) = upload.original(image, data) else {
            return;
        };
        if s.copy(source, image).is_none() {
            return;
        }
        self.serial = self.serial.wrapping_add(1).max(1);
        s.pixels = upload.bank + HEADER as u32;
        s.serial = self.serial;
    }
    pub fn original(
        &self,
        slot: u32,
        key: u32,
        indices: &[u8],
        palette: &[u8],
    ) -> Option<(u64, &[u16])> {
        let s = self.sheets.get(slot as usize)?;
        if s.serial == 0
            || s.pixels != key
            || indices != &s.installed[..PIXELS]
            || palette != &s.installed[PIXELS..]
        {
            return None;
        }
        Some((s.serial, &s.source))
    }
}
