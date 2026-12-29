//! The five effective bits of green start above the marker in RGB565.
//! Only the rasterizer's marker blend averages all six.
use crate::records::Records;
pub(super) type Rgb = [u32; 3];

#[derive(Clone, Copy)]
pub(crate) struct Target<'a> {
    pub buffers: Option<&'a crate::pixel_buffers::Buffers>,
    pub records: Records<'a>,
    pub pixels: u32,
    pub pitch: u32,
    pub width: i32,
    pub height: i32,
    pub palette: u32,
    pub texture: u32,
    pub rows: u32,
    pub wide: bool,
}

impl Target<'_> {
    /// A frame command can move the origin into a larger back buffer.
    /// The display reserves room beyond the last row for points and an
    /// extra four-bit texel. Keep the same pitch across the row boundary.
    pub fn address(&self, x: i32, y: i32) -> u32 {
        self.pixels
            .wrapping_add((y as u32).wrapping_mul(self.pitch))
            .wrapping_add((2 * x) as u32)
    }
    #[inline]
    pub fn pixel(&self, key: u32) -> u32 {
        self.records.u16(key) as u32
    }
    #[inline]
    pub fn put(&self, key: u32, colour: u32) {
        self.records.set_u16(key, colour as u16)
    }
    #[inline]
    pub fn row(&self, start: u32, count: u32, mut shade: impl FnMut(u32, u32) -> Option<u32>) {
        if let Some(buffers) = self.buffers {
            return buffers.row(start.wrapping_sub(self.pixels), count, shade);
        }
        for i in 0..count {
            let at = start + 2 * i;
            if let Some(colour) = shade(i, self.pixel(at)) {
                self.put(at, colour);
            }
        }
    }

    pub fn source(&self) -> Option<&crate::pixel_buffers::Source> {
        self.buffers.and_then(|b| b.source())
    }
}

/// The row loop selects the checked frame-local texture once. The
/// ordinary record implementation also works for short or aliased data.
pub(super) trait Image {
    fn texel(&self, index: u32) -> u32;
    fn ink(&self, index: u32) -> u32;
    fn modulate(&self, colour: Rgb, light: Rgb) -> Rgb;
}

impl Image for Target<'_> {
    fn texel(&self, index: u32) -> u32 {
        self.records.u8(self.texture + index) as u32
    }
    fn ink(&self, index: u32) -> u32 {
        self.records.u16(self.palette + 2 * index) as u32
    }
    fn modulate(&self, colour: Rgb, light: Rgb) -> Rgb {
        core::array::from_fn(|i| {
            self.records.u8(super::MULTIPLY + 32 * light[i] + colour[i]) as u32
        })
    }
}
impl Image for crate::pixel_buffers::Source {
    fn texel(&self, index: u32) -> u32 {
        self.texel(index)
    }
    fn ink(&self, index: u32) -> u32 {
        self.ink(index)
    }
    fn modulate(&self, colour: Rgb, light: Rgb) -> Rgb {
        core::array::from_fn(|i| self.product(((light[i] & 127) << 5) | (colour[i] & 31)))
    }
}

/// Most solid colours clamp a byte at 127 before converting to five bits.
pub(super) fn shade(rgb: [u8; 3]) -> Rgb {
    rgb.map(|channel| u32::from(channel.min(127)) >> 2)
}

#[inline]
pub(super) fn pack([r, g, b]: Rgb, wide: bool) -> u32 {
    ((r << 5 | g) << (5 + u32::from(wide))) | b
}

#[inline]
pub(super) fn unpack(pixel: u32, wide: bool) -> Rgb {
    let g = 5 + u32::from(wide);
    [(pixel >> (g + 5)) & 31, (pixel >> g) & 31, pixel & 31]
}

#[inline]
pub(super) fn scale(rgb: Rgb, light: Rgb, shift: u32) -> Rgb {
    core::array::from_fn(|i| (rgb[i] * light[i]) >> shift)
}

#[inline]
pub(super) fn change(old: u32, gain: Rgb, subtract: bool, wide: bool) -> u32 {
    let base = unpack(old, wide);
    pack(
        core::array::from_fn(|i| {
            if subtract {
                base[i].saturating_sub(gain[i])
            } else {
                (base[i] + gain[i]).min(31)
            }
        }),
        wide,
    )
}

/// Add red and blue in parallel, carrying into the unused neighbouring
/// bits, then shift each result back into its original channel.
#[inline]
pub(super) fn mix(a: u32, b: u32, wide: bool) -> u32 {
    let (ends, middle) = if wide {
        (0xf81f, 0x07c0)
    } else {
        (0x7c1f, 0x03e0)
    };
    let average = |mask| (((a & mask) + (b & mask)) >> 1) & mask;
    average(ends) | average(middle)
}

#[inline]
pub(super) fn half(a: u32, b: u32) -> u32 {
    let average = |mask| (((a & mask) + (b & mask)) >> 1) & mask;
    average(0xf81f) | average(0x07e0)
}

/// Edge and line steps first truncate the signed high half, then round
/// to the nearest multiple of eight. Descending edges use the same rule.
pub(super) fn weight(delta: u32, inverse: u32) -> u32 {
    let high = ((delta as i32 as i64 * inverse as i32 as i64) >> 32) as u32;
    high.wrapping_mul(4).wrapping_add(4) & !7
}
