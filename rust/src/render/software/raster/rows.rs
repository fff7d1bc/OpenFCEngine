//! RGB565 row painters. The accumulators deliberately carry from one
//! packed lane to the next. Palette index zero always preserves the pixel.
use super::super::pixels::{Image, change, half, pack, unpack};
use super::{Attributes, BLUE, GREEN, LEVEL, Material, RED, Raster, Target, U, V};

fn pair(lo: u32, hi: u32) -> u32 {
    (lo & 0xffff) | (hi << 16)
}

fn flat(t: &Target<'_>, m: &Material, at: u32, count: u32, a: Attributes) {
    let gb = pair(a[BLUE], a[GREEN]);
    let red = a[RED] << 16;
    let gb_step = pair(m.dx[BLUE], m.dx[GREEN]);
    let red_step = m.dx[RED] << 16;
    t.row(at, count, |i, old| {
        // A carry out of blue contributes to green. Red advances alone.
        let shade = gb.wrapping_add(i.wrapping_mul(gb_step));
        let high = red.wrapping_add(i.wrapping_mul(red_step));
        let gain = [high >> 26, shade >> 26, (shade >> 10) & 63];
        Some(change(old, gain, m.mode == Raster::Subtract, true))
    });
}

fn texture(t: &Target<'_>, image: &impl Image, m: &Material, at: u32, count: u32, a: Attributes) {
    let (mut u, mut v) = (a[U], a[V]);
    t.row(at, count, |_, _| {
        // Plain UVs are independent 16.16 lanes. Sloping video quads
        // can overshoot by a fraction of a texel. Clamp before wrapping.
        let row = if t.rows == 0 {
            (v >> 16) & 255
        } else if (v as i32) < 0 {
            0
        } else {
            (v >> 16).min(t.rows - 1)
        };
        let index = image.texel((row << 8) | ((u >> 16) & 255));
        u = u.wrapping_add(m.dx[U]);
        v = v.wrapping_add(m.dx[V]);
        (index != 0).then(|| image.ink(index))
    });
}

/// All other texture paths pack two 8.8 coordinates in one word.
fn uv(a: Attributes) -> u32 {
    pair(a[U] >> 8, a[V] >> 8)
}
fn index(uv: u32) -> u32 {
    ((uv >> 16) & 0xff00) | ((uv >> 8) & 255)
}

fn indexed(t: &Target<'_>, image: &impl Image, m: &Material, at: u32, count: u32, a: Attributes) {
    use Raster::*;
    let mut cursor = uv(a);
    let step = uv(m.dx);
    let banked = matches!(m.mode, Bank | BankMarker | BankAdd | BankSubtract);
    let marker = matches!(m.mode, Marker | BankMarker);
    let blend = !marker && m.mode != Bank;
    let subtract = matches!(m.mode, TextureSubtract | TintSubtract | BankSubtract);
    let light = if banked { a[LEVEL] } else { 0 };
    let delta = if banked { m.dx[LEVEL] } else { 0 };
    let mut phase = light << 22;
    let mut bank = (light >> 10) & 63;
    t.row(at, count, |_, old| {
        let texel = image.texel(index(cursor));
        let (fraction, carry) = phase.overflowing_add(delta << 22);
        let next = (bank + ((delta >> 10) & 255) + u32::from(carry)) & 255;
        let result = if texel != 0 {
            // Add/subtract use the advanced bank. Opaque and marker
            // paths still see the bank at the start of this pixel.
            let page = if blend { next } else { bank };
            let colour = image.ink((page << 8) | texel);
            let value = if blend {
                let mut gain = unpack(colour, true);
                if let Some(tint) = m.tint {
                    gain = image.modulate(gain, tint);
                }
                change(old, gain, subtract, true)
            } else if marker && colour & 32 != 0 {
                half(colour, old)
            } else {
                colour
            };
            Some(value)
        } else {
            None
        };
        phase = fraction;
        bank = next;
        cursor = cursor.wrapping_add(step);
        result
    });
}

fn lit(t: &Target<'_>, image: &impl Image, m: &Material, at: u32, count: u32, a: Attributes) {
    let mut cursor = uv(a);
    let step = uv(m.dx);
    // This time red carries into green. Blue has a separate high word.
    let mut rg = pair(a[RED], a[GREEN]);
    let rg_step = pair(m.dx[RED], m.dx[GREEN]);
    let mut blue = a[BLUE] << 16;
    let blue_step = m.dx[BLUE] << 16;
    t.row(at, count, |_, old| {
        let texel = image.texel(index(cursor));
        let result = if texel != 0 {
            let gain = image.modulate(
                unpack(image.ink(texel), true),
                [(rg >> 10) & 63, rg >> 26, blue >> 26],
            );
            let value = if m.mode == Raster::LitAdd {
                change(old, gain, false, true)
            } else {
                pack(gain.map(|n| n & 31), true)
            };
            Some(value)
        } else {
            None
        };
        cursor = cursor.wrapping_add(step);
        rg = rg.wrapping_add(rg_step);
        blue = blue.wrapping_add(blue_step);
        result
    });
}

pub(super) fn draw(t: &Target<'_>, m: &Material, at: u32, count: u32, a: Attributes) {
    if let Some(image) = t.source() {
        paint(t, image, m, at, count, a)
    } else {
        paint(t, t, m, at, count, a)
    }
}

fn paint(t: &Target<'_>, image: &impl Image, m: &Material, at: u32, count: u32, a: Attributes) {
    use Raster::*;
    match m.mode {
        Add | Subtract => flat(t, m, at, count, a),
        Texture => texture(t, image, m, at, count, a),
        Lit | LitAdd => lit(t, image, m, at, count, a),
        #[cfg(test)]
        White => t.row(at, count, |_, _| Some(0xffff)),
        _ => indexed(t, image, m, at, count, a),
    }
}

#[cfg(test)]
mod tests {
    use super::super::super::module_tests::with_target;
    use super::super::LANES;
    use super::*;
    #[test]
    fn packed_texture_and_light_carry() {
        let packed = uv([0x12345678, 0x89abcdef, 0, 0, 0, 0]);
        assert_eq!(packed, 0xabcd3456);
        assert_eq!(index(packed), 0xab34);
        assert_eq!(pair(65535, 1) + 1, 0x20000);
        with_target(3, 1, 6, |t| {
            t.records.set_u8(t.texture, 1);
            for bank in 0..4 {
                t.put(t.palette + 2 * (bank * 256 + 1), bank + 1);
            }
            let mut delta = [0; LANES];
            delta[LEVEL] = 1;
            let mut a = [0; LANES];
            a[LEVEL] = 1023;
            let mut m = Material {
                mode: Raster::Bank,
                tint: None,
                dx: delta,
            };
            indexed(&t, &t, &m, t.pixels, 3, a);
            let row = || [0, 2, 4].map(|i| t.pixel(t.pixels + i));
            assert_eq!(row(), [1, 2, 2]);
            m.mode = Raster::BankAdd;
            indexed(&t, &t, &m, t.pixels, 3, a);
            assert_eq!(row(), [3, 4, 4]);
            // A negative increment wraps to the previous bank.
            m.dx[LEVEL] = u32::MAX;
            a[LEVEL] = 1024;
            m.mode = Raster::Bank;
            indexed(&t, &t, &m, t.pixels, 3, a);
            assert_eq!(row(), [2, 1, 1]);
        });
    }

    fn check_add(
        t: &Target<'_>,
        offset: u32,
        n: u32,
        (mut gb, mut red, dgb, dr): (u32, u32, u32, u32),
    ) {
        let start = t.pixels - 9;
        let mut bytes: [u8; 1313] = core::array::from_fn(|i| (67 * i + 32) as u8);
        t.records.write_bytes(start, &bytes);
        let mut delta = [0; LANES];
        delta[BLUE] = dgb & 65535;
        delta[GREEN] = dgb >> 16;
        delta[RED] = dr >> 16;
        let mut a = [0; LANES];
        a[BLUE] = gb & 65535;
        a[GREEN] = gb >> 16;
        a[RED] = red >> 16;
        let m = Material {
            mode: Raster::Add,
            tint: None,
            dx: delta,
        };
        flat(t, &m, start + offset, n, a);
        for i in 0..n {
            let at = (offset + 2 * i) as usize;
            let old = u16::from_le_bytes([bytes[at], bytes[at + 1]]) as u32;
            let r = ((old >> 11) + (red >> 26)).min(31);
            let g = (((old >> 6) & 31) + (gb >> 26)).min(31);
            let b = ((old & 31) + ((gb >> 10) & 63)).min(31);
            let pixel = ((r << 11) | (g << 6) | b) as u16;
            bytes[at..at + 2].copy_from_slice(&pixel.to_le_bytes());
            gb = gb.wrapping_add(dgb);
            red = ((red & 0xffff0000) | old).wrapping_add(dr);
        }
        let mut actual = [0; 1313];
        t.records.read_bytes(start, &mut actual);
        assert_eq!(actual, bytes);
    }

    #[test]
    fn full_and_partial_additive_rows_preserve_both_guards() {
        with_target(640, 1, 1280, |t| {
            for offset in [16, 17] {
                for n in 0..=33 {
                    check_add(&t, offset, n, (0, 0, 0, 0));
                    check_add(&t, offset, n, (0x03ffffff, 0x04000000, 1, 0xfc000000));
                    check_add(
                        &t,
                        offset,
                        n,
                        (0x010003ff, 0x12340000, 0x0b830769, 0x04a70000),
                    );
                }
                check_add(&t, offset, 639, (0, 0, 0xfc00f800, 0x03450000));
                check_add(&t, offset, 640, (u32::MAX, 0xffff0000, 0, 0));
            }
        });
    }
}
