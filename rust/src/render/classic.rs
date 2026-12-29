//! Hold one software picture independently of the display and replay buffers.
use super::output::ORIGINAL;

/// The Classic renderer uses the same mid-tone curve as the HD shader.
/// The signed steps are stored as 0..4 followed by -1..-4.
pub fn brightness(look: i32) -> i32 {
    let code = (look & crate::profile::settings::BRIGHTNESS) >> 20;
    if code <= 4 { code } else { 4 - code }
}
pub fn channel(v: u16, max: i32, level: i32) -> u16 {
    let v = i32::from(v);
    ((v * max * 8 + v * (max - v) * level + 4 * max) / (8 * max)) as u16
}
pub fn midtone(rgb: u16, level: i32) -> u16 {
    (channel(rgb >> 11, 31, level) << 11)
        | (channel((rgb >> 5) & 63, 63, level) << 5)
        | channel(rgb & 31, 31, level)
}
pub const WIDTH: usize = ORIGINAL.w as usize;
pub const HEIGHT: usize = ORIGINAL.h as usize;
pub const STRIDE: usize = WIDTH * 2;
pub const BYTES: usize = STRIDE * HEIGHT;

pub struct Frame {
    pixels: [u16; WIDTH * HEIGHT],
    tones: [u16; 65536],
    level: i32,
    pub ready: bool,
    adjusted: bool,
}

impl Frame {
    pub const fn new() -> Self {
        Self {
            pixels: [0; WIDTH * HEIGHT],
            tones: [0; 65536],
            level: 0,
            ready: false,
            adjusted: false,
        }
    }
    pub fn pixels(&mut self) -> &mut [u16] {
        &mut self.pixels
    }
    pub fn adjusted(&self) -> bool {
        self.ready && self.adjusted
    }

    /// The replay cache is always raw. Apply the current brightness to
    /// the held copy only, so a rewind never compounds a previous curve.
    pub fn copy(&mut self, src: &[u8], pitch: usize, look: i32) {
        let level = brightness(look);
        self.adjusted = level != 0;
        if self.adjusted && level != self.level {
            for (rgb, to) in self.tones.iter_mut().enumerate() {
                *to = midtone(rgb as u16, level);
            }
            self.level = level;
        }
        let source = src.chunks(pitch);
        for (row, to) in source.zip(self.pixels.as_chunks_mut::<WIDTH>().0.iter_mut()) {
            for (pair, out) in row.as_chunks::<2>().0.iter().zip(to) {
                let rgb = u16::from_ne_bytes(*pair);
                *out = if self.adjusted {
                    self.tones[usize::from(rgb)]
                } else {
                    rgb
                };
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::Mutex;
    static HELD: Mutex<Frame> = Mutex::new(Frame::new());

    #[test]
    fn padded_classic_rows_keep_raw_history_and_reapply_the_selected_curve() {
        let mut frame = HELD.lock().unwrap();
        let stride = STRIDE + 17;
        let mut input = vec![0xff; stride * (HEIGHT - 1) + STRIDE];
        for (y, row) in input.chunks_mut(stride).enumerate() {
            for (x, pair) in row[..STRIDE].as_chunks_mut::<2>().0.iter_mut().enumerate() {
                pair.copy_from_slice(&((x + WIDTH * y) as u16).to_ne_bytes())
            }
        }
        let original = input.clone();
        frame.ready = true;
        for code in [4, 0, 4, 8, 2, 7] {
            let look = code << 20;
            let level = brightness(look);
            frame.copy(&input, stride, look);
            assert_eq!(frame.adjusted(), code != 0);
            for (i, &pixel) in frame.pixels().iter().enumerate() {
                assert_eq!(pixel, midtone(i as u16, level))
            }
        }
        frame.ready = false;
        assert!(!frame.adjusted());
        assert_eq!(input, original);
        assert_eq!(BYTES, 614400);
    }
}
