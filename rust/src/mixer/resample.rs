//! Interpolate at the current source time. Phase zero is an exact copy.
//! Circular samples wrap through the loop. One-shots extend their endpoints.
use super::Format;

const HALF: usize = 24;
const TAPS: usize = 2 * HALF;
pub(super) const PHASES: usize = 1024;
type Coefficients = [f32; TAPS];

pub(crate) struct Filter<const N: usize>([Coefficients; N]);

impl Filter<PHASES> {
    pub const EMPTY: Self = Self([[0.0; TAPS]; PHASES]);
    /// Generate a normalized Blackman-windowed sinc before device startup.
    pub fn initialize(&mut self, sine: impl Fn(f64) -> f64, cosine: impl Fn(f64) -> f64) {
        for (phase, row) in self.0.iter_mut().enumerate().skip(1) {
            let mut sum = 0.0;
            let mut coeff = [0.0; TAPS];
            for (i, c) in coeff.iter_mut().enumerate() {
                let x = core::f64::consts::PI
                    * (i as f64 - (HALF - 1) as f64 - phase as f64 / PHASES as f64);
                let window =
                    0.42 + 0.5 * cosine(x / HALF as f64) + 0.08 * cosine(2.0 * x / HALF as f64);
                *c = (sine(x) / x) * window;
                sum += *c;
            }
            *row = coeff.map(|c| (c / sum) as f32);
        }
    }
    /// A menu click always runs at a quarter of the output rate. Copy just
    /// these phases so conversion can run off the mixer lock.
    pub fn menu(&self) -> Filter<4> {
        Filter(core::array::from_fn(|i| self.0[i * (PHASES / 4)]))
    }
}

pub(super) struct Wave<'a> {
    pub data: &'a [u8],
    pub format: Format,
    pub looping: bool,
}

impl Wave<'_> {
    pub fn length(&self) -> usize {
        self.data.len() / self.format.block()
    }
    fn index(&self, position: i64) -> usize {
        let length = self.length() as i64;
        if (0..length).contains(&position) {
            position as usize
        } else if self.looping {
            position.rem_euclid(length) as usize
        } else {
            position.clamp(0, length - 1) as usize
        }
    }
    #[inline]
    fn sample(&self, index: usize, channel: usize) -> f32 {
        let at = index * self.format.block() + channel * self.format.width;
        if self.format.width == 1 {
            (i32::from(self.data[at]) - 128) as f32 * (1.0 / 128.0)
        } else {
            f32::from(i16::from_le_bytes([self.data[at], self.data[at + 1]])) * (1.0 / 32768.0)
        }
    }
    #[inline]
    pub fn read<const N: usize>(
        &self,
        filter: &Filter<N>,
        at: usize,
        phase: usize,
        channel: usize,
    ) -> f32 {
        if phase == 0 {
            return self.sample(at, channel);
        }
        if phase == N {
            return self.sample(self.index(at as i64 + 1), channel);
        }
        let start = at as i64 - (HALF as i64 - 1);
        let mut sum = 0.0;
        let taps = &filter.0[phase];
        if start >= 0 && start as usize + TAPS <= self.length() {
            // The common case has no per-tap wrapping or format decision.
            let stride = self.format.block();
            let offset = start as usize * stride + channel * self.format.width;
            let data = &self.data[offset..];
            if self.format.width == 1 {
                for (i, &w) in taps.iter().enumerate() {
                    let sample = (i32::from(data[i * stride]) - 128) as f32 * (1.0 / 128.0);
                    sum += w * sample;
                }
            } else {
                for (i, &w) in taps.iter().enumerate() {
                    let j = i * stride;
                    let value = i16::from_le_bytes([data[j], data[j + 1]]);
                    sum += w * (f32::from(value) * (1.0 / 32768.0));
                }
            }
        } else {
            for (i, &w) in taps.iter().enumerate() {
                sum += w * self.sample(self.index(start + i as i64), channel);
            }
        }
        sum
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    use crate::mixer::RATE;

    fn bank() -> Filter<PHASES> {
        let mut f = Filter::EMPTY;
        f.initialize(f64::sin, f64::cos);
        f
    }

    #[test]
    fn one_frame_and_unaligned_stereo_retain_dc_on_every_phase() {
        let filter = bank();
        let mut packed = vec![0x55];
        for _ in 0..80 {
            packed.extend((-24576_i16).to_le_bytes());
            packed.extend(8192_i16.to_le_bytes());
        }
        for looping in [false, true] {
            let stereo = Wave {
                data: &[0, 255],
                format: Format::new(2, 8, 22050).unwrap(),
                looping,
            };
            let wide = Wave {
                data: &packed[1..],
                format: Format::new(2, 16, 22050).unwrap(),
                looping,
            };
            for p in 0..PHASES {
                assert!((stereo.read(&filter, 0, p, 0) + 1.0).abs() < 2e-6);
                assert!((stereo.read(&filter, 0, p, 1) - 127.0 / 128.0).abs() < 2e-6);
                assert!((wide.read(&filter, 40, p, 0) + 0.75).abs() < 2e-6);
                assert!((wide.read(&filter, 40, p, 1) - 0.25).abs() < 2e-6);
            }
        }
    }

    #[test]
    fn finite_edges_and_short_loops_equal_explicit_padding() {
        let filter = bank();
        let data = [128, 4, 128, 112, 128, 235];
        let format = Format::new(2, 8, 22050).unwrap();
        for looping in [false, true] {
            let tiny = Wave {
                data: &data,
                format,
                looping,
            };
            let mut padded = Vec::new();
            for index in -(TAPS as i32)..3 + TAPS as i32 {
                let j = if looping {
                    index.rem_euclid(3)
                } else {
                    index.clamp(0, 2)
                } as usize;
                padded.extend(&data[2 * j..2 * j + 2]);
            }
            let full = Wave {
                data: &padded,
                format,
                looping: false,
            };
            for at in 0..3 {
                for p in [0, 128, 512, 983, 1024] {
                    assert_eq!(tiny.read(&filter, at, p, 0), 0.0);
                    assert!(
                        (tiny.read(&filter, at, p, 1) - full.read(&filter, at + TAPS, p, 1)).abs()
                            < 2e-6
                    );
                }
            }
            assert_eq!(
                tiny.read(&filter, 2, 1024, 1),
                tiny.read(&filter, if looping { 0 } else { 2 }, 0, 1)
            );
        }
    }

    #[test]
    fn source_phase_and_image_rejection_at_each_stock_rate() {
        use core::f64::consts::TAU;
        let filter = bank();
        for (rate, bits) in [(11025, 8), (14260, 8), (22050, 8), (22050, 16)] {
            let mut data = Vec::new();
            for i in 0..100 {
                let value = 0.6 * (TAU * 2.0 * f64::from(i % 5) / 5.0).sin();
                if bits == 8 {
                    data.push((128.0 + (value * 128.0).round()) as u8);
                } else {
                    data.extend(((value * 32768.0).round() as i16).to_le_bytes());
                }
            }
            let wave = Wave {
                data: &data,
                format: Format::new(1, bits, rate).unwrap(),
                looping: true,
            };
            let (mut pass, mut quadrature, mut mirror, mut orthogonal, mut error, mut held_error) =
                (0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
            for i in 0..RATE {
                let index = i * rate;
                let at = (index / RATE % 100) as usize;
                let angle = TAU * f64::from(index % (5 * RATE)) / f64::from(5 * RATE);
                let phase =
                    (f64::from(index % RATE) / f64::from(RATE) * PHASES as f64 + 0.5) as usize;
                let expected = 0.6 * (2.0 * angle).sin();
                let held = f64::from(wave.read(&filter, at, 0, 0));
                let out = f64::from(wave.read(&filter, at, phase, 0));
                pass += out * (2.0 * angle).sin();
                quadrature += out * (2.0 * angle).cos();
                mirror += out * (3.0 * angle).sin();
                orthogonal += out * (3.0 * angle).cos();
                error += (out - expected).powi(2);
                held_error += (held - expected).powi(2);
            }
            assert!((2.0 * pass / f64::from(RATE) - 0.6).abs() < 0.004);
            assert!((2.0 * quadrature / f64::from(RATE)).abs() < 0.0001);
            assert!(mirror.hypot(orthogonal) / pass < 0.001);
            assert!(error < held_error * 0.0001);
        }
    }
}
