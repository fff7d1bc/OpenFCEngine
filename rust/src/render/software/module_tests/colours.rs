use super::super::pixels::{change, half, mix, pack, scale, unpack, weight};

fn high(a: u32, b: u32) -> u32 {
    let product = i64::from(a as i32) * i64::from(b as i32);
    let upper = product.div_euclid(1i64 << 32) as u32;
    upper.wrapping_add(upper & 1).wrapping_mul(4)
}

#[test]
fn signed_products_round_after_the_high_half() {
    let limits = [
        0, 1, 2, 4, 0x7fff, 0x8000, 0x8001, 0xffff, 0x7fffffff, 0x80000000, 0x80000001, 0xfffffffc,
        0xfffffffe, 0xffffffff,
    ];
    for a in limits {
        for b in limits {
            assert_eq!(weight(a, b), high(a, b));
        }
    }
    let mut seed = 0x30435512u32;
    for n in 1..4000 {
        let factor = (1 << 30) / n;
        for _ in 0..32 {
            seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
            assert_eq!(weight(seed, factor), high(seed, factor));
            assert_eq!(
                weight(seed << 16, factor),
                high((seed % 65536) * 65536, factor)
            );
        }
    }
}

#[test]
fn all_packed_colours_and_channel_limits_in_both_display_layouts() {
    for wide in [false, true] {
        let factor = if wide { 2u32 } else { 1 };
        let encode = |[r, g, b]: [u32; 3]| b.min(31) + factor * (32 * g.min(31) + 1024 * r.min(31));
        let decode = |p: u32| [(p / factor / 1024) % 32, (p / factor / 32) % 32, p % 32];
        let white = encode([31; 3]);
        for raw in 0..=65535 {
            let colour = decode(raw);
            assert_eq!(unpack(raw, wide), colour);
            assert_eq!(pack(colour, wide), raw & white);
            assert_eq!(change(raw, colour, true, wide), 0);
            assert_eq!(change(raw, [31, 32, 63], false, wide), white);
            for j in 0..8 {
                let other = (j * 10007 + raw * 243 + 0x5421) % 65536;
                let delta = decode(other);
                let sum = core::array::from_fn(|i| colour[i] + delta[i]);
                let diff = core::array::from_fn(|i| colour[i].saturating_sub(delta[i]));
                assert_eq!(mix(raw, other, wide), encode(sum.map(|x| x / 2)));
                assert_eq!(change(raw, delta, false, wide), encode(sum));
                assert_eq!(change(raw, delta, true, wide), encode(diff));
                let scaled = scale(colour, delta.map(|n| 8 * n), 7);
                assert_eq!(scaled, core::array::from_fn(|i| colour[i] * delta[i] / 16));
                if wide {
                    let green = (((raw / 32) % 64) + ((other / 32) % 64)) / 2;
                    let want = encode([sum[0] / 2, 0, sum[2] / 2]) + 32 * green;
                    assert_eq!(half(raw, other), want);
                }
            }
        }
        for c in 0..32 {
            for gain in 0..64 {
                let level = c * gain / 32;
                assert_eq!(scale([c; 3], [gain; 3], 5), [level; 3]);
                for base in 0..32u32 {
                    let bg = encode([base; 3]);
                    assert_eq!(
                        change(bg, [level; 3], false, wide),
                        encode([base + level; 3])
                    );
                    assert_eq!(
                        change(bg, [level; 3], true, wide),
                        encode([base.saturating_sub(level); 3])
                    );
                }
            }
        }
    }
    assert_eq!(half(32, 32), 32);
    assert_eq!(half(0xffff, 0xffff), 0xffff);
    assert_eq!(half(0xffff, 0), 0x7bef);
}
