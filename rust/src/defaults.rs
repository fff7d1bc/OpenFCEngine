//! Build the writable front-end and world tables on a freshly allocated page.
//! The game and replay files use 32-bit record keys. No key is a host pointer.
#![forbid(unsafe_code)]
mod captions;
mod controls;
mod geometry;
mod menus;
mod panels;
mod terrain;
#[cfg(test)]
mod tests;

const FIRST: u32 = crate::records::storage::WORLD;
pub const PAGE: usize = crate::records::storage::PAGE as usize;
const KEYBOARD: u32 = 0x486574;
const UNKNOWN: u32 = 0x48676c;
const PEER: &str = "Linked player";

pub struct World<'a>(&'a mut [u8; PAGE]);

impl<'a> World<'a> {
    pub fn new(page: &'a mut [u8; PAGE]) -> Self {
        Self(page)
    }

    pub fn initialize(&mut self) {
        self.host();
        // Both dialog rows and controller presets point into the caption bank.
        self.language();
        self.menus();
        self.controls();
        self.geometry();
        self.raster();
    }

    fn bytes(&mut self, key: u32, bytes: &[u8]) {
        let start = (key - FIRST) as usize;
        self.0[start..start + bytes.len()].copy_from_slice(bytes);
    }

    fn word(&mut self, key: u32, value: u32) {
        self.bytes(key, &value.to_le_bytes());
    }

    fn words(&mut self, key: u32, values: &[u32]) {
        for (i, &value) in values.iter().enumerate() {
            self.word(key + i as u32 * 4, value);
        }
    }

    fn half(&mut self, key: u32, value: u16) {
        self.bytes(key, &value.to_le_bytes());
    }

    fn float(&mut self, key: u32, value: f32) {
        self.word(key, value.to_bits());
    }

    fn text(&mut self, key: u32, width: u32, text: &str) {
        let length = text.len() as u32;
        assert!(length < width);
        self.bytes(key, text.as_bytes());
        self.bytes(key + length, &[0]);
    }

    // All generated file and control labels are ASCII and shorter than 31 bytes.
    // Use fixed storage here, before any game systems have been initialized.
    fn format_label(&mut self, end: &mut u32, args: core::fmt::Arguments<'_>) -> u32 {
        let label = crate::panel::Text::<32>::new(args);
        let text = label.as_c_str().to_str().unwrap();
        assert!(text.len() < 31);
        self.prepend(end, text)
    }

    fn prepend(&mut self, end: &mut u32, name: &str) -> u32 {
        let width = (name.len() as u32 + 1).next_multiple_of(4);
        *end -= width;
        self.text(*end, width, name);
        *end
    }

    fn host(&mut self) {
        // Q16 texture coordinates and inclusive clip limits in quarter pixels.
        // Screen x increases in the opposite direction in this projection.
        self.float(0x4845f0, 65536.0);
        self.float(0x484660, -(640.0 * 4.0 - 1.0));
        self.float(0x484664, 480.0 * 4.0 - 1.0);
    }

    fn raster(&mut self) {
        self.words(0x48c988, &[640, 480]);
        for (i, plane) in [0.0, 0.0, 640.0, 480.0].into_iter().enumerate() {
            self.float(0x48c990 + i as u32 * 4, plane);
        }
    }
}
