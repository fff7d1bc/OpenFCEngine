//! Integer polygon walk. X uses signed 16.16, texture coordinates use
//! wrapping 10.22 and light uses 12.20. Both sides sample before stepping.
use super::{
    commands::Corner,
    material::{BLENDING, Scan},
    pixels::{Image, Rgb, Target, change, mix, pack, scale, shade, unpack, weight},
    polygon::Face,
};

#[derive(Clone, Copy, Default)]
struct Sample {
    x: u32,
    u: u32,
    v: u32,
    rgb: Rgb,
}
impl Sample {
    fn at(v: Corner) -> Self {
        Self {
            x: (v.x as u32) << 16,
            u: u32::from(v.u) << 22,
            v: u32::from(v.v) << 22,
            rgb: v.rgb.map(|n| u32::from(n) << 20),
        }
    }
    fn rate(self, to: Self, extent: i32) -> Self {
        let inv = 0x40000000 / extent as u32;
        let step = |a: u32, b: u32| weight(b.wrapping_sub(a), inv);
        Self {
            x: step(self.x, to.x),
            u: step(self.u, to.u),
            v: step(self.v, to.v),
            rgb: core::array::from_fn(|i| step(self.rgb[i], to.rgb[i])),
        }
    }
    fn advance(&mut self, step: Self, n: u32) {
        let add = |value: &mut u32, delta: u32| *value = value.wrapping_add(n.wrapping_mul(delta));
        add(&mut self.x, step.x);
        add(&mut self.u, step.u);
        add(&mut self.v, step.v);
        for (value, delta) in self.rgb.iter_mut().zip(step.rgb) {
            add(value, delta);
        }
    }
    fn uv(self, lit: bool) -> u32 {
        // Lit bytes retain both extra high bits of U when ORing the row.
        ((self.v >> 14) & 0xff00) | ((self.u >> 22) & if lit { 1023 } else { 255 })
    }
    fn nibble(self, t: &impl Image) -> u32 {
        let byte = t.texel(((self.v >> 15) & 0x7f80) | ((self.u >> 23) & 127));
        if self.u & 0x400000 == 0 {
            byte >> 4
        } else {
            byte & 15
        }
    }
}

#[derive(Clone, Copy, Default)]
struct Edge {
    end: usize,
    start: Sample,
    step: Sample,
}

impl Edge {
    fn extend(&mut self, face: &Face, y: i32, forward: bool) -> bool {
        let mut a = face.vertices[self.end];
        if i32::from(a.y) > y {
            return true;
        }
        let count = face.bounds.count;
        for _ in 0..count {
            self.end = (self.end + if forward { 1 } else { count - 1 }) % count;
            let b = face.vertices[self.end];
            if b.y > a.y {
                self.start = Sample::at(a);
                self.step = self
                    .start
                    .rate(Sample::at(b), i32::from(b.y) - i32::from(a.y));
                return true;
            }
            a = b;
        }
        false
    }
}

fn solid(t: &Target<'_>, face: &Face, path: Scan, at: u32, count: u32) {
    let gain = shade(face.vertices[0].rgb);
    let colour = pack(gain, t.wide);
    t.row(at, count, |_, old| {
        let value = if path == Scan::Tint {
            change(old, gain, face.blend != 2, t.wide)
        } else if face.style & BLENDING != 0 {
            mix(colour, old, t.wide)
        } else {
            colour
        };
        Some(value)
    });
}

// A plain gradient wraps at five bits. Independent positions let the
// compiler process several pixels together, including on an odd pitch.
fn gradient(t: &Target<'_>, face: &Face, at: u32, count: u32, a: Sample, step: Sample) {
    t.row(at, count, |i, old| {
        let rgb = core::array::from_fn(|k| {
            let channel = a.rgb[k].wrapping_add(step.rgb[k].wrapping_mul(i));
            (channel >> 22) & 31
        });
        let ink = pack(rgb, t.wide);
        Some(if face.style & BLENDING != 0 {
            mix(ink, old, t.wide)
        } else {
            ink
        })
    });
}

fn texture(
    t: &Target<'_>,
    image: &impl Image,
    face: &Face,
    at: u32,
    count: u32,
    mut a: Sample,
    step: Sample,
) {
    t.row(at, count, |_, old| {
        let index = image.texel(a.uv(false));
        let light = a.rgb.map(|n| (n >> 22) & 63);
        a.advance(step, 1);
        if index == 0 {
            return None;
        }
        let gain = scale(unpack(image.ink(index), t.wide), light, 5);
        Some(change(old, gain, face.blend != 2, t.wide))
    });
}

fn nibbles(
    t: &Target<'_>,
    image: &impl Image,
    face: &Face,
    at: u32,
    count: u32,
    mut a: Sample,
    step: Sample,
) {
    let mixed = face.style & BLENDING != 0;
    let light = face.vertices[0].rgb.map(|n| u32::from(n) >> 2);
    // Only the opaque path advances its destination before the first
    // write. On a full row that can reach column width.
    let start = if mixed { at } else { at + 2 };
    t.row(start, count, |_, old| {
        let index = a.nibble(image);
        a.advance(step, 1);
        if index == 0 {
            return None;
        }
        let colour = image.ink(index);
        let value = if mixed && face.blend != 1 {
            let gain = scale(unpack(colour, true), light, 5);
            change(old, gain, face.blend != 2, true)
        } else if mixed && colour & 32 != 0 {
            mix(colour, old, true)
        } else {
            colour
        };
        Some(value)
    });
}

fn bytes(
    (t, image): (&Target<'_>, &impl Image),
    face: &Face,
    lit: bool,
    at: u32,
    count: u32,
    mut a: Sample,
    step: Sample,
) {
    let mask = if lit && face.style & BLENDING == 0 {
        0
    } else {
        32
    };
    let light = face.vertices[0].rgb.map(u32::from);
    t.row(at, count, |_, old| {
        let index = image.texel(a.uv(lit));
        a.advance(step, 1);
        if index == 0 {
            return None;
        }
        let colour = image.ink(index);
        let ink = if lit {
            pack(
                scale(unpack(colour, true), light, 7).map(|n| n.min(31)),
                true,
            )
        } else {
            colour
        };
        Some(if colour & mask != 0 {
            mix(ink, old, true)
        } else {
            ink
        })
    });
}

fn span(t: &Target<'_>, face: &Face, path: Scan, y: i32, mut a: Sample, mut b: Sample) {
    if a.x as i32 > b.x as i32 {
        core::mem::swap(&mut a, &mut b);
    }
    let x = a.x as i32 >> 16;
    let end = b.x as i32 >> 16;
    if x >= face.width || end <= 0 || x >= end {
        return;
    }
    // The full span fixes the slope, even when both ends are clipped.
    let step = a.rate(b, end - x);
    let start = x.max(0);
    a.advance(step, (start - x) as u32);
    let at = t.address(start, y);
    let count = (end.min(face.width) - start) as u32;
    if let Some(image) = t.source() {
        paint((t, image), face, path, at, count, a, step)
    } else {
        paint((t, t), face, path, at, count, a, step)
    }
}

fn paint(
    (t, image): (&Target<'_>, &impl Image),
    face: &Face,
    path: Scan,
    at: u32,
    count: u32,
    a: Sample,
    step: Sample,
) {
    match path {
        Scan::Flat | Scan::Tint => solid(t, face, path, at, count),
        Scan::Shade => gradient(t, face, at, count, a, step),
        Scan::Texture => texture(t, image, face, at, count, a, step),
        Scan::Nibbles => nibbles(t, image, face, at, count, a, step),
        Scan::Byte | Scan::Modulate => {
            bytes((t, image), face, path == Scan::Modulate, at, count, a, step)
        }
    }
}

pub(super) fn draw(t: &Target<'_>, face: &Face, path: Scan) {
    if face.width <= 0 {
        return;
    }
    let mut left = Edge {
        end: face.bounds.first,
        ..Edge::default()
    };
    let mut right = left;
    let mut y = face.bounds.top;
    while y < face.bounds.bottom {
        if !left.extend(face, y, false) || !right.extend(face, y, true) {
            return;
        }
        let stop = face
            .bounds
            .bottom
            .min(i32::from(face.vertices[left.end].y))
            .min(i32::from(face.vertices[right.end].y));
        if stop <= y {
            return;
        }
        if y < 0 {
            let skip = (stop.min(0) - y) as u32;
            left.start.advance(left.step, skip);
            right.start.advance(right.step, skip);
            // The lit-texture route advances the second edge's X twice
            // during a top clip. Its UV and light still advance once.
            if path == Scan::Texture {
                right.start.x = right.start.x.wrapping_add(skip.wrapping_mul(right.step.x));
            }
            y += skip as i32;
        }
        while y < stop {
            span(t, face, path, y, left.start, right.start);
            left.start.advance(left.step, 1);
            right.start.advance(right.step, 1);
            y += 1;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::super::module_tests::with_target;
    use super::*;
    #[test]
    fn lit_bytes_keep_extra_u_bits_and_high_nibbles_come_first() {
        with_target(1, 1, 2, |t| {
            let mut u = 0x30435512u32;
            for _ in 0..3999 * 32 {
                u = u.wrapping_mul(1664525).wrapping_add(1013904223);
                let v = !u.wrapping_mul(7);
                let a = Sample {
                    u,
                    v,
                    ..Default::default()
                };
                let x = (u / 4194304) % 256;
                let y = (v / 4194304) % 256;
                assert_eq!(a.uv(false), 256 * y + x);
                assert_eq!(a.uv(true), (256 * y) | (u / 4194304));
                t.records.set_u8(t.texture + 128 * y + x / 2, u as u8);
                assert_eq!(
                    a.nibble(&t),
                    if x % 2 == 1 { u % 16 } else { (u % 256) / 16 }
                );
            }
        });
    }
}
