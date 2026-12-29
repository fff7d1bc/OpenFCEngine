//! Reconstruct source colours before lighting. Coverage and half-blend
//! markers still come from the original indexed draw. Every output uses
//! at most one neighbour in each direction, including the sharp filter.
use core::array::from_fn;

pub const SIDE: usize = 256;
pub const PIXELS: usize = SIDE * SIDE;
pub const ROW: usize = SIDE * 2;
const SHARP: i32 = 4;

/// Stable upscaling.fcp IDs. Direct colour (1) is a diagnostic control.
pub fn factor(mode: i32) -> usize {
    match mode {
        1 => 1,
        2 => 2,
        3 | SHARP => 4,
        _ => 0,
    }
}

#[derive(Clone, Copy)]
pub struct Art<'a> {
    pub source: &'a [u16; PIXELS],
    pub indices: &'a [u8; PIXELS],
    pub neutral: &'a [u8; ROW],
}

type Rgb = [i32; 3];
fn unpack(c: u16) -> Rgb {
    [10, 5, 0].map(|shift| i32::from((c >> shift) & 31))
}
fn pack([r, g, b]: Rgb) -> u16 {
    (r << 10 | g << 5 | b) as u16
}

fn diagonal(a: Rgb, b: Rgb, c: Rgb, d: Rgb) -> i32 {
    fn distance(a: Rgb, b: Rgb) -> i32 {
        let [r, g, b] = from_fn(|i| a[i] - b[i]);
        2 * r * r + 3 * g * g + b * b
    }
    let ad = distance(a, d);
    let bc = distance(b, c);
    192 * (bc - ad) / (ad + bc + 32)
}

/// Keep the three five-bit channels 16 bits apart while filtering.
/// Even 31 * 256 + 128 fits entirely in its lane.
fn lanes([r, g, b]: Rgb) -> u64 {
    let [r, g, b] = [r, g, b].map(|v| u64::from(v as u8));
    (r << 32) | (g << 16) | b
}

/// Coordinates in eighths of a texel. Equal diagonal gradients give
/// bilinear weights. Otherwise favour the smoother planar split.
fn sample([a, b, c, d]: [u64; 4], cross: i32, x: i32, y: i32) -> Rgb {
    let mut w = 4 * x * y;
    if cross > 0 {
        w += ((x.min(y) * 32 - w) * cross + 128) / 256;
    } else {
        w -= (w * (-cross) + 128) / 256;
    }
    let bx = x * 32 - w;
    let cy = y * 32 - w;
    let base = 256 - bx - cy - w;
    let [base, bx, cy, w] = [base, bx, cy, w].map(|v| u64::from(v as u16));
    let value = (a * base + b * bx + c * cy + d * w + 0x0080_0080_0080) >> 8;
    [32, 16, 0].map(|n| ((value >> n) & 31) as i32)
}

fn step(delta: i32) -> i32 {
    (delta + delta.signum() * 8) / 16
}

#[derive(Clone, Copy)]
struct Contrast {
    low: i32,
    high: i32,
    center: i32,
}
impl Contrast {
    fn new(v: i32, neighbours: [i32; 4]) -> Self {
        let low = neighbours.into_iter().fold(v, i32::min);
        let high = neighbours.into_iter().fold(v, i32::max);
        let delta = 4 * v - neighbours.into_iter().sum::<i32>();
        // Five-bit unsharp mask. Never brighten a local maximum or
        // darken a local minimum.
        let center = (v + step(delta).clamp(-2, 2)).clamp(low, high);
        Self { low, high, center }
    }

    fn steepen(self, v: i32) -> i32 {
        let span = self.high - self.low;
        if span <= 5 || v <= self.low || v >= self.high {
            return v;
        }
        let offset = (2 * v - self.high - self.low) * (span - 5).min(8);
        (v + step(offset).clamp(-4, 4)).clamp(self.low, self.high)
    }
}

impl Art<'_> {
    fn group(self, i: usize) -> u16 {
        let index = self.indices[i] as usize;
        let colour = self.source[i];
        if index == 0 || colour == 0 {
            return 0;
        }
        1 + (colour >> 15) + u16::from((self.neutral[2 * index] & 32) >> 4)
    }

    pub fn enlarge(self, out: &mut [u16], mode: i32) {
        let scale = factor(mode);
        if scale < 2 {
            return;
        }
        let stride = SIDE * scale;
        let half = scale / 2;
        let position = |side: usize, k: usize| if side == 0 { half - 1 - k } else { half + k };
        let fraction = |k: usize| ((2 * k + 1) * 4 / scale) as i32;
        for y in 0..SIDE {
            let rows = [y.saturating_sub(1), (y + 1).min(SIDE - 1)];
            for x in 0..SIDE {
                let i = y * SIDE + x;
                let start = scale * (y * stride + x);
                let group = self.group(i);
                if group == 0 {
                    for j in 0..scale {
                        let row = start + j * stride;
                        out[row..row + scale].fill(self.source[i]);
                    }
                    continue;
                }
                let columns = [x.saturating_sub(1), (x + 1).min(SIDE - 1)];
                let tap = |x: usize, y: usize| {
                    let other = y * SIDE + x;
                    unpack(self.source[if self.group(other) == group { other } else { i }])
                };
                let a = unpack(self.source[i]);
                let [left, right] = columns.map(|other| tap(other, y));
                let [top, bottom] = rows.map(|other| tap(x, other));
                let sharp = (mode == SHARP).then(|| {
                    from_fn::<_, 3, _>(|n| {
                        Contrast::new(a[n], [left[n], right[n], top[n], bottom[n]])
                    })
                });
                let center = sharp.map_or(a, |range| range.map(|c| c.center));
                for (sy, c) in [top, bottom].into_iter().enumerate() {
                    for (sx, b) in [left, right].into_iter().enumerate() {
                        let d = tap(columns[sx], rows[sy]);
                        let cross = diagonal(a, b, c, d);
                        let samples = [center, b, c, d].map(lanes);
                        for j in 0..half {
                            let row = start + position(sy, j) * stride;
                            for k in 0..half {
                                let mut value = sample(samples, cross, fraction(k), fraction(j));
                                if let Some(range) = sharp {
                                    value = from_fn(|n| range[n].steepen(value[n]));
                                }
                                out[row + position(sx, k)] = pack(value);
                            }
                        }
                    }
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn edges_stay_monotone_symmetric_and_bounded() {
        for low in 0..32 {
            for high in low..32 {
                let mut last = low;
                for i in low..=high {
                    let v = Contrast::new(i, [low, high, i, i]).steepen(i);
                    assert!((last..=high).contains(&v) && (v - i).abs() <= 4);
                    let reverse = Contrast::new(31 - i, [31 - low, 31 - high, 31 - i, 31 - i]);
                    assert_eq!(v, 31 - reverse.steepen(31 - i));
                    if high - low <= 5 || i == low || i == high {
                        assert_eq!(i, v);
                    }
                    last = v;
                }
            }
        }
        let shift = |v, others| Contrast::new(v, others).center - v;
        assert_eq!(shift(16, [0, 0, 0, 30]), 2);
        assert_eq!(shift(16, [30, 30, 30, 2]), -2);
        assert_eq!(shift(31, [2; 4]), 0);
        assert_eq!(shift(0, [30; 4]), 0);
        assert_eq!(shift(10, [9, 17, 20, 20]), -1);
        assert_eq!(shift(21, [22, 14, 11, 11]), 1);
    }
    #[test]
    fn smoother_diagonal_suppresses_colour_at_a_corner() {
        let red = unpack(0x7c00);
        let blue = unpack(0x1f);
        let ac = diagonal(red, blue, blue, blue);
        assert!(ac < 0 && diagonal(red, red, blue, red) > 0);
        let shade = |cross| pack(sample([red, blue, blue, blue].map(lanes), cross, 3, 3));
        let corner = shade(ac);
        assert!(corner < shade(0) && corner > 0x1f && corner & 0x3e0 == 0);
        assert_eq!([-1, 0, 1, 2, 3, 4, 5].map(factor), [0, 0, 1, 2, 4, 4, 0]);
    }
}
