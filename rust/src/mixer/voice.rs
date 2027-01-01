//! Each voice tracks its position in source frames. The device requests
//! output frames and the game reads a byte offset. Keep the voice's first
//! frame within each request so splitting it into blocks preserves the cursor.
use super::{
    Format, Levels, RATE,
    resample::{Filter, PHASES, Wave},
};

/// Hundredths of a decibel. The original signed division follows a
/// wrapping 32-bit product for both gain and stereo position.
fn decibels(value: u32, pan: bool) -> i32 {
    let factor = if pan { 20000 } else { 10000 };
    let scaled = value.wrapping_mul(factor) as i32 / 127;
    ((scaled - 10000) / 6).clamp(-10000, if pan { 10000 } else { 0 })
}

#[derive(Clone, Copy)]
pub(super) struct Voice {
    pub id: u32,
    pub sample: Option<usize>,
    pub format: Format,
    pub playing: bool,
    pub looping: bool,
    pub speech: bool,
    pub mixed: bool,
    pub position: f64,
    pub volume: i32,
    pub first: usize,
    pub origin: f64,
    pub laps: u32,
    pub gains: [f32; 2],
}
impl Voice {
    pub const EMPTY: Self = Self {
        id: 0,
        sample: None,
        format: Format {
            channels: 1,
            width: 1,
            rate: 0,
        },
        playing: false,
        looping: false,
        speech: false,
        mixed: false,
        position: 0.0,
        volume: 0,
        first: 0,
        origin: 0.0,
        laps: 0,
        gains: [1.0; 2],
    };
    pub fn set_levels(&mut self, volume: u32, pan: u32, power: impl Fn(f32) -> f32) {
        self.volume = decibels(volume, false);
        let pan = decibels(pan, true);
        let scale = |db: i32| {
            if db <= -10000 {
                0.0
            } else {
                power(db as f32 / 2000.0)
            }
        };
        let gain = scale(self.volume);
        self.gains = [gain; 2];
        if pan < 0 {
            self.gains[1] *= scale(pan);
        }
        if pan > 0 {
            self.gains[0] *= scale(-pan);
        }
    }

    pub fn mix(
        &mut self,
        data: &[u8],
        filter: &Filter<PHASES>,
        first: usize,
        out: &mut [[f32; 2]],
        levels: Levels,
    ) {
        let wave = Wave {
            data,
            format: self.format,
            looping: self.looping,
        };
        let length = wave.length();
        if length == 0 {
            return;
        }
        let gain = if self.speech {
            levels.speech as f32 * 0.01
        } else if levels.muted && self.format.channels == 1 && self.format.width == 2 {
            0.0
        } else {
            1.0
        };
        let [left, right] = self.gains.map(|x| x * gain);
        let step = f64::from(self.format.rate) / f64::from(RATE);
        // Long device requests are split into several blocks. A voice that
        // starts midway contributes only after its own first frame.
        if first == 0 || !self.mixed {
            self.origin = self.position;
            self.first = first;
            self.laps = 0;
            self.mixed = true;
        }
        for frame in out {
            let mut at = self.position as usize;
            if at >= length {
                if !self.looping {
                    self.playing = false;
                    self.position = 0.0;
                    break;
                }
                self.position -= length as f64;
                self.laps += 1;
                at = self.position as usize;
                if at >= length {
                    self.position = 0.0;
                    at = 0;
                }
            }
            let phase = ((self.position - at as f64) * PHASES as f64 + 0.5) as usize;
            let l = wave.read(filter, at, phase, 0);
            let r = if self.format.channels > 1 {
                wave.read(filter, at, phase, 1)
            } else {
                l
            };
            frame[0] += l * left;
            frame[1] += r * right;
            self.position += step;
        }
    }

    /// Interpolate between requests. A changed rate can never advance
    /// beyond the frame actually consumed, including across a ring wrap.
    pub fn cursor(
        &self,
        bytes: usize,
        stamp: u64,
        frames: usize,
        clock: impl FnOnce() -> (u64, u64),
    ) -> u32 {
        if bytes == 0 {
            return 0;
        }
        let block = self.format.block();
        let mut pos = self.position;
        if self.playing && self.mixed && frames != 0 {
            let (now, frequency) = clock();
            let elapsed = now.wrapping_sub(stamp) as f64 * f64::from(RATE) / frequency as f64;
            let out = (elapsed.min(frames as f64) - self.first as f64).max(0.0);
            let length = (bytes / block) as f64;
            pos = self.origin + out * f64::from(self.format.rate) / f64::from(RATE);
            let end = self.position + length * f64::from(self.laps);
            pos = pos.min(end);
            if pos >= length && length > 0.0 {
                pos %= length;
            }
        }
        (pos as u32).wrapping_mul(block as u32) % bytes as u32
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn gain_and_pan_wrap_the_product_before_signed_division() {
        for pan in [false, true] {
            for n in 0_u32..65536 {
                for sample in [n, n.wrapping_neg(), 0x4512092d_u32.wrapping_mul(n)] {
                    let product = (u64::from(sample) * if pan { 20000 } else { 10000 }) as u32;
                    let signed = if product < 1 << 31 {
                        i64::from(product)
                    } else {
                        i64::from(product) - 4294967296
                    };
                    let expected =
                        ((signed / 127 - 10000) / 6).clamp(-10000, if pan { 10000 } else { 0 });
                    assert_eq!(i64::from(decibels(sample, pan)), expected);
                }
            }
        }
        assert_eq!(decibels(0, false), -1666);
        assert_eq!(decibels(127, false), 0);
        assert_eq!(decibels(64, true), 13);
    }
}
