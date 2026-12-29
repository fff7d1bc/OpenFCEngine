//! Draw the original setup lettering at drawable resolution. Each pair
//! of digits is a point in the eight-unit grid. Spaces lift the pen.
#[cfg(not(test))]
use crate::render_ffi::decoder::sqrt;
#[cfg(test)]
fn sqrt(x: f32) -> f32 {
    x.sqrt()
}

pub const ALPHABET: &[u8; 63] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-./'<>_+?!()[]#&,=@~$%^{};`";
const STROKES: [&[u8]; ALPHABET.len()] = [
    b"08305088 1666",                       // A
    b"080070818374047485877808",            // B
    b"801001071888",                        // C
    b"08006082866808",                      // D
    b"80000888 0464",                       // E
    b"800008 0464",                         // F
    b"801001071878878454",                  // G
    b"0008 8088 0484",                      // H
    b"2060 4048 2868",                      // I
    b"8087781807",                          // J
    b"0008 0480 2488",                      // K
    b"000888",                              // L
    b"0800448088",                          // M
    b"08008880",                            // N
    b"107081877818070110",                  // O
    b"08007081837404",                      // P
    b"107081877818070110 5588",             // Q
    b"08007081837404 4488",                 // R
    b"80100103147485877808",                // S
    b"0080 4048",                           // T
    b"000718788780",                        // U
    b"00385880",                            // V
    b"0018447880",                          // W
    b"0088 0880",                           // X
    b"004480 4448",                         // Y
    b"00800888",                            // Z
    b"107081877818070110",                  // 0
    b"124048",                              // 1
    b"01107081837414050888",                // 2
    b"0080547485877808",                    // 3
    b"600585 6068",                         // 4
    b"8000047485877808",                    // 5
    b"80100107187887857404",                // 6
    b"008028",                              // 7
    b"107081837414030110 1405071878878574", // 8
    b"8474140301107081877808",              // 9
    b"1464",                                // -
    b"4748",                                // .
    b"0880",                                // /
    b"4032",                                // '
    b"700478",                              // <
    b"108418",                              // >
    b"0888",                                // _
    b"044484 4048",                         // +
    b"0110708182734445 4748",               // ?
    b"4045 4748",                           // !
    b"60222668",                            // (
    b"20626628",                            // )
    b"60202868",                            // [
    b"20606828",                            // ]
    b"3038 6068 0383 0686",                 // #
    b"887638212030506163170738586683",      // &
    b"474837",                              // ,
    b"0282 0686",                           // =
    b"8778180701107081773726326266",        // @
    b"052343655383",                        // ~
    b"81100103148485877808 4048",           // $
    b"0010110100 0880 7787887877",          // %
    b"044084",                              // ^
    b"60404324454868",                      // {
    b"20404364454828",                      // }
    b"4243 464837",                         // ;
    b"2110",                                // `
];
fn distance(edge: &[u8], x: f32, y: f32) -> f32 {
    let [a, b, c, d] = [edge[0], edge[1], edge[2], edge[3]].map(f32::from);
    let (dx, dy) = (c - a, d - b);
    let (px, py) = (x - (a - 48.0), y - (b - 48.0));
    let t = ((px * dx + py * dy) / (dx * dx + dy * dy)).clamp(0.0, 1.0);
    let (x, y) = (px - dx * t, py - dy * t);
    x * x + y * y
}

pub fn rasterize(pixels: &mut [u32], stride: usize, cell: usize) {
    let unit = cell as f32 / 11.0;
    for (index, path) in STROKES.iter().enumerate() {
        for y in 0..cell {
            let row = (y + cell * (index / 10)) * stride + cell * (index % 10);
            for x in 0..cell {
                let px = (x as f32 + 0.5) / unit - 1.5;
                let py = (y as f32 + 0.5) / unit - 1.5;
                let mut best = 100.0f32;
                for line in path.split(|&v| v == b' ') {
                    for edge in line.windows(4).step_by(2) {
                        if edge[..2] != edge[2..] {
                            best = best.min(distance(edge, px, py));
                        }
                    }
                }
                let coverage = (0.5 + (0.62 - sqrt(best)) * unit).clamp(0.0, 1.0);
                pixels[row + x] = 0x00ff_ffff | (((255.0 * coverage) as u32) << 24);
            }
        }
    }
}

pub struct Rim {
    pub edge: i32,
    pub rim: u32,
    pub center: Option<(i32, u32)>,
}
pub fn band(height: f32, row: i32, selected: bool, muted: bool) -> Rim {
    let radius = height * 0.5;
    let y = ((row as f32 + 0.5) - radius).abs();
    let edge = (radius - sqrt(radius * radius - y * y)) as i32;
    let rim = if muted {
        0x283963
    } else if selected {
        0xffbe1e
    } else {
        0x1467ff
    };
    let width = radius / 7.0;
    let center = (radius - y > width).then(|| {
        let r = radius - width;
        let inset = (radius - sqrt(r * r - y * y) + 0.5) as i32;
        let shade = (y * y / (radius * radius) * 55.0) as u32;
        let color = if selected {
            0x251000 + shade * 0x020100
        } else {
            0x020624 + shade * 0x000103
        };
        (inset, color)
    });
    Rim { edge, rim, center }
}

/// Keep the version suffix visible even if a map's file name spans more
/// than two rows. Prefer a nearby space at the break.
pub fn wrap<'a>(name: &'a [u8], bottom: &'a mut [u8; 28]) -> (&'a [u8], &'a [u8]) {
    let n = name.len();
    let mut split = n.div_ceil(2).min(28);
    let mut best = 7;
    for (j, &byte) in name.iter().enumerate().take(29).skip(n.saturating_sub(28)) {
        let distance = j.abs_diff(n / 2);
        if byte == b' ' && distance < best {
            split = j;
            best = distance;
        }
    }
    let (top, rest) = name.split_at(split);
    let rest = rest.strip_prefix(b" ").unwrap_or(rest);
    if rest.len() <= 28 {
        return (top, rest);
    }
    bottom[..12].copy_from_slice(&rest[..12]);
    bottom[12..15].copy_from_slice(b"...");
    bottom[15..].copy_from_slice(&name[n - 13..]);
    (top, bottom)
}
