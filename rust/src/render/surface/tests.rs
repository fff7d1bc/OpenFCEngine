use super::*;
use crate::records::fixture;
const WIDTH: i32 = 7;
const HEIGHT: i32 = 5;
const PITCH: u32 = 18;
const BYTES: usize = PITCH as usize * HEIGHT as usize;
const SOURCE: u32 = 0x40ffed;
const DESTINATION: u32 = 0x410101;

#[test]
fn dimensions_use_byte_pitch_and_the_full_edge_limit() {
    for size in [i32::MIN, -1, 0, 8193, i32::MAX] {
        assert!(Layout::new(size, 1).is_none());
        assert!(Layout::new(1, size).is_none());
    }
    assert_eq!(Layout::new(8192, 8192).unwrap().bytes(), 134217728);
    for width in 1..=8192 {
        let layout = Layout::new(width, 9).unwrap();
        assert_eq!(layout.pitch, 4 * ((width as u32).div_ceil(2)));
        assert_eq!(layout.bytes(), 36 * ((width as u32).div_ceil(2)));
    }
}

fn surface(base: u32) -> Surface {
    Surface {
        base,
        layout: Layout {
            width: WIDTH,
            height: HEIGHT,
            pitch: PITCH,
        },
    }
}
#[test]
fn clear_and_fill_leave_row_padding_and_guards_alone() {
    fixture(0x400000, 0x20000, |r| {
        let dst = surface(SOURCE);
        for colour in [0, 0xb7e5] {
            r.write_bytes(dst.base - 1, &[0x3c; BYTES + 2]);
            dst.fill(r, colour);
            for y in 0..HEIGHT as u32 {
                for x in 0..WIDTH as u32 {
                    assert_eq!(r.u16(dst.row(y) + 2 * x), colour);
                }
                for i in 2 * WIDTH as u32..PITCH {
                    assert_eq!(r.u8(dst.row(y) + i), 0x3c);
                }
            }
            assert_eq!(r.u8(dst.base - 1), 0x3c);
            assert_eq!(r.u8(dst.base + BYTES as u32), 0x3c);
        }
    });
}

fn transfer(r: Records<'_>, same: bool, x: i32, y: i32, area: Rect) {
    let source = surface(if same { DESTINATION } else { SOURCE });
    let target = surface(DESTINATION);
    let input: [u8; BYTES] = core::array::from_fn(|i| (2 * i + 1) as u8);
    let mut expected = if same { input } else { [0x55; BYTES] };
    r.write_bytes(target.base, &expected);
    r.write_bytes(source.base, &input);
    // Evaluate each destination pixel against a frozen source, including
    // transfers where copying in the wrong order would overwrite a row.
    for j in 0..HEIGHT {
        for i in 0..WIDTH {
            let u = i64::from(i) - i64::from(x);
            let v = i64::from(j) - i64::from(y);
            let a = i64::from(area.x) + u;
            let b = i64::from(area.y) + v;
            if (0..i64::from(area.width)).contains(&u)
                && (0..i64::from(area.height)).contains(&v)
                && (0..i64::from(WIDTH)).contains(&a)
                && (0..i64::from(HEIGHT)).contains(&b)
            {
                let from = b as usize * PITCH as usize + 2 * a as usize;
                let to = j as usize * PITCH as usize + 2 * i as usize;
                expected[to..to + 2].copy_from_slice(&input[from..from + 2]);
            }
        }
    }
    target.copy(r, x, y, source, area);
    let mut actual = [0; BYTES];
    r.read_bytes(target.base, &mut actual);
    assert_eq!(actual, expected, "same {same}, ({x},{y}), {area:?}");
}

#[test]
fn overlapping_and_independent_copies_match_the_same_clipping_model() {
    fixture(0x400000, 0x20000, |r| {
        for same in [false, true] {
            for y in -6..=6 {
                for x in -8..=8 {
                    for j in -1..3 {
                        for i in -1..4 {
                            for (width, height) in [(WIDTH, HEIGHT), (3, 2), (i32::MAX, i32::MAX)] {
                                transfer(
                                    r,
                                    same,
                                    x,
                                    y,
                                    Rect {
                                        x: i,
                                        y: j,
                                        width,
                                        height,
                                    },
                                );
                            }
                        }
                    }
                }
            }
            for (x, y, sx, sy, width, height) in [
                (i32::MIN, 0, 0, 0, i32::MAX, 1),
                (0, 0, i32::MIN, i32::MAX, i32::MAX, i32::MAX),
                (0, 0, 1, 1, -1, 2),
                (0, i32::MAX, 0, 0, 1, 1),
            ] {
                transfer(
                    r,
                    same,
                    x,
                    y,
                    Rect {
                        x: sx,
                        y: sy,
                        width,
                        height,
                    },
                );
            }
        }
    });
}
