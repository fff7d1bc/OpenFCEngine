//! Translate each polygon's packed surfaces once. A mapping belongs to
//! exactly one synchronous draw. The painter has no host calls, callbacks
//! or allocation changes. It never keeps a pointer or a slice of the arena.
use crate::{
    records::Records,
    render::software::{MULTIPLY, Polygon, Target},
};

struct Range {
    ptr: *mut u8,
    len: u32,
}

impl Range {
    fn new(r: Records<'_>, base: u32, len: u32) -> Option<Self> {
        // A directory entry describes the contiguous bytes remaining
        // in one allocation. It can cover several 64 KiB pages.
        if len == 0 || len > r.remaining(base) {
            return None;
        }
        Some(Self {
            ptr: r.host_buffer(base, len as usize),
            len,
        })
    }

    fn overlaps(&self, other: &Self) -> bool {
        // Compare host addresses as well as respecting allocation sizes.
        // Two different keys can describe overlapping storage.
        let a = self.ptr.addr();
        let b = other.ptr.addr();
        a < b + other.len as usize && b < a + self.len as usize
    }

    #[inline]
    fn word(&self, offset: u32) -> u32 {
        assert!(offset < self.len - 1);
        // SAFETY: both bytes are in this live range. A packed pixel
        // need not start at an aligned address.
        let raw = unsafe { self.ptr.add(offset as usize).cast::<u16>().read_unaligned() };
        u32::from(u16::from_le(raw))
    }
    #[inline]
    fn byte(&self, offset: u32) -> u32 {
        assert!(offset < self.len);
        // SAFETY: this read stays in the live range checked above.
        u32::from(unsafe { self.ptr.add(offset as usize).read() })
    }
}

pub(crate) struct Buffers {
    frame: Range,
    source: Option<Source>,
}

pub(crate) struct Source {
    texture: Range,
    palette: Range,
    multiply: Range,
}

impl Buffers {
    fn map(t: &Target<'_>, width: i32, height: i32, textured: bool) -> Option<Self> {
        // Reserve the trailing nibble pixel too. On a short surface or
        // an aliased texture use the ordinary checked record path.
        let r = t.records;
        let rows = u32::try_from(height.max(t.height)).ok()?;
        let columns = u32::try_from(width.max(t.width)).ok()?;
        if columns.checked_mul(2)? > t.pitch {
            return None;
        }
        let bytes = t.pitch.checked_mul(rows)?.checked_add(2)?;
        let frame = Range::new(r, t.pixels, bytes)?;
        if !textured {
            return Some(Self {
                frame,
                source: None,
            });
        }
        let texture = Range::new(r, t.texture, 65536)?;
        let palette = Range::new(r, t.palette, r.remaining(t.palette).min(131072))?;
        let multiply = Range::new(r, MULTIPLY, 4096)?;
        if palette.len < 512
            || t.rows != 0
            || frame.overlaps(&texture)
            || frame.overlaps(&palette)
            || frame.overlaps(&multiply)
        {
            return None;
        }
        Some(Self {
            frame,
            source: Some(Source {
                texture,
                palette,
                multiply,
            }),
        })
    }
    #[inline]
    pub(crate) fn source(&self) -> Option<&Source> {
        self.source.as_ref()
    }

    /// Apply a local colour calculation to one contiguous scanline.
    /// No Rust references to these bytes are formed, even briefly.
    #[inline]
    pub(crate) fn row(
        &self,
        offset: u32,
        count: u32,
        mut shade: impl FnMut(u32, u32) -> Option<u32>,
    ) {
        assert!(count <= (self.frame.len.saturating_sub(offset)) / 2);
        for i in 0..count {
            // SAFETY: the count check covers both bytes of every pixel.
            // Each iteration has its own address, possibly unaligned.
            let p = unsafe {
                self.frame
                    .ptr
                    .add(offset as usize + 2 * i as usize)
                    .cast::<u16>()
            };
            // SAFETY: the framebuffer is initialized and remains mapped.
            let old = u32::from(u16::from_le(unsafe { p.read_unaligned() }));
            if let Some(colour) = shade(i, old) {
                // SAFETY: the shader only samples this polygon's inputs.
                // No session callback, reallocation or unbind can occur here.
                unsafe { p.write_unaligned((colour as u16).to_le()) }
            }
        }
    }
}

impl Source {
    #[inline]
    pub(crate) fn texel(&self, index: u32) -> u32 {
        self.texture.byte(index)
    }
    #[inline]
    pub(crate) fn ink(&self, index: u32) -> u32 {
        self.palette.word(2 * index)
    }
    #[inline]
    pub(crate) fn product(&self, index: u32) -> u32 {
        self.multiply.byte(index)
    }
}

/// Keep construction private. The only consumer is the closed software
/// polygon walk, so a session callback cannot replace an active page.
pub(crate) fn draw(t: Target<'_>, polygon: Polygon) {
    let buffers = Buffers::map(&t, polygon.width(), polygon.height(), polygon.textured());
    polygon.paint(&Target {
        buffers: buffers.as_ref(),
        ..t
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    fn target(r: Records<'_>) -> Target<'_> {
        Target {
            buffers: None,
            records: r,
            pixels: 0x50fffd,
            pitch: 16,
            width: 8,
            height: 4,
            wide: true,
            palette: 0x550003,
            texture: 0x520001,
            rows: 0,
        }
    }

    #[test]
    fn short_cross_page_and_overlapping_ranges_never_enter_the_fast_path() {
        fixture(0x480000, 0x100000, |r| {
            let t = target(r);
            let good = Buffers::map(&t, 8, 4, true).unwrap();
            good.row(2, 1, |_, _| Some(0x9abc));
            assert_eq!(r.u16(0x50ffff), 0x9abc);
            let good = good.source().unwrap();
            r.set_u8(t.texture + 65535, 121);
            assert_eq!(good.texel(65535), 121);
            r.set_u16(t.palette + 2 * 65535, 0x2345);
            assert_eq!(good.ink(65535), 0x2345);
            for bad in [
                Target {
                    texture: t.pixels + 2,
                    ..t
                },
                Target {
                    palette: t.pixels + 16,
                    ..t
                },
                Target {
                    pixels: t.texture + 3,
                    ..t
                },
                Target {
                    pixels: t.palette + 5,
                    ..t
                },
                Target {
                    pixels: MULTIPLY + 3,
                    ..t
                },
                Target {
                    texture: 0x570001,
                    ..t
                },
                Target {
                    palette: 0x57fe01,
                    ..t
                },
                Target {
                    pixels: 0x580000 - 65,
                    ..t
                },
                Target {
                    pixels: 0x600000,
                    ..t
                },
                Target {
                    pitch: u32::MAX,
                    ..t
                },
                Target { pitch: 15, ..t },
                Target { rows: 12, ..t },
            ] {
                assert!(Buffers::map(&bad, 8, 4, true).is_none());
            }
        });
    }

    #[test]
    fn palette_that_overlaps_the_destination_is_sampled_in_pixel_order() {
        use crate::render::RGB565;
        use crate::render::software::{BACK_PITCH, FRAME, REQUEST, draw, viewport};
        fixture(0x480000, 0x100000, |r| {
            let t = target(r);
            viewport(r, 8, 4);
            r.set_u8(RGB565, 1);
            r.set_u32(REQUEST, 4);
            r.set_u32(BACK_PITCH, t.pitch);
            r.set_u32(FRAME, t.pixels);
            let p = 0x560000;
            // Each row samples ink one. Its first write replaces the
            // blue in ink two, which is read later in the same row.
            r.set_u8(p + 4, 0xe4);
            r.set_u8(p + 5, 7);
            r.set_u32(p + 16, t.pixels - 4);
            r.set_u32(p + 20, t.texture);
            r.set_u16(t.pixels - 2, 0x7c00);
            r.set_u16(t.pixels, 0x001f);
            r.write_bytes(t.texture, &[1, 2]);
            for (i, (x, y, u)) in [(0, 0, 0), (2, 0, 2), (2, 1, 2), (0, 1, 0)]
                .into_iter()
                .enumerate()
            {
                let i = i as u32;
                r.set_u16(p + 40 + i * 4, x * 4);
                r.set_u16(p + 42 + i * 4, y * 4);
                r.set_u8(p + 8 + i * 2, u);
            }
            draw(r, p, 0).unwrap();
            assert_eq!(r.u16(t.pixels), 0x7c00);
            assert_eq!(r.u16(t.pixels + 2), 0x7c00);
        });
    }
}
