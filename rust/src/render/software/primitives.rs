//! Points, lines and solid rectangles. The same blend request subtracts
//! a point's intensity but adds a line's. A line omits its last endpoint.
use super::{
    RECIP,
    commands::{Bounds, Command, scale},
    material::BLENDING,
    pixels::{Rgb, Target, change, mix, pack, shade, weight},
    submit::RECIPROCALS,
};

fn line(target: &Target<'_>, cmd: &Command, b: Bounds, mut plot: impl FnMut(u32)) {
    let mut x = i32::from(cmd.corners[b.first].x);
    let last = i32::from(cmd.corners[b.first ^ 1].x);
    let mut y = b.top;
    let length = last.abs_diff(x);
    let height = (b.bottom - y) as u32;
    // PC line rounding includes one extra step in both the numerator
    // and reciprocal. Longer clipped segments can exceed the lookup table.
    let extent = length.max(height) + 1;
    let inverse = if extent < RECIPROCALS {
        let r = target.records;
        r.u32(r.u32(RECIP) + 4 * extent)
    } else {
        0x40000000 / extent
    };
    if length <= height {
        let step = weight(((last - x + 1) as u32) << 16, inverse);
        let mut cursor = (x as u32) << 16;
        loop {
            plot(target.address(cursor as i32 >> 16, y));
            cursor = cursor.wrapping_add(step);
            y += 1;
            if y >= b.bottom {
                break;
            }
        }
    } else {
        let step = weight((height + 1) << 16, inverse);
        let mut cursor = (y as u32) << 16;
        let sign = (last - x).signum();
        while x != last {
            plot(target.address(x, y));
            cursor = cursor.wrapping_add(step);
            y += ((cursor as i32 >> 16) - y).signum();
            x += sign;
        }
    }
}

fn rectangle(target: &Target<'_>, cmd: &Command, mode: u32, rgb: Rgb) {
    let [a, b, ..] = cmd.corners;
    let x = scale(a.x, mode);
    let y = scale(a.y, mode);
    let size = |n| {
        if mode == 0 && n == 1 {
            1
        } else {
            scale(n, mode)
        }
    };
    let right = (x + size(b.x)).min(target.width);
    let bottom = (y + size(b.y)).min(target.height);
    let x = x.max(0);
    let y = y.max(0);
    if x >= right || y >= bottom {
        return;
    }
    let colour = pack(rgb, target.wide);
    let mut row = target.address(x, y);
    for _ in y..bottom {
        for col in 0..(right - x) as u32 {
            let at = row + 2 * col;
            let value = if cmd.style & BLENDING == 0 {
                colour
            } else if cmd.blend == 2 {
                change(target.pixel(at), rgb, false, target.wide)
            } else {
                mix(target.pixel(at), colour, target.wide)
            };
            target.put(at, value);
        }
        // The first row uses the byte pitch. Subsequent rows step in words.
        row += target.pitch & !1;
    }
}

pub(super) fn draw(target: &Target<'_>, cmd: &Command, b: Bounds, mode: u32) {
    let a = cmd.corners[0];
    let rgb = shade(a.rgb);
    let colour = pack(rgb, target.wide);
    let kind = cmd.style & 7;
    let plot = |at| {
        let value = if cmd.style & BLENDING != 0 && cmd.blend == 2 {
            change(target.pixel(at), rgb, kind == 1, target.wide)
        } else {
            colour
        };
        target.put(at, value);
    };
    match kind {
        1 => {
            const SIZES: [i32; 10] = [1, 0, 2, 0, 2, 3, 3, 0, 4, 4];
            let size = SIZES.get(mode as usize).copied().unwrap_or(0);
            for y in 0..size {
                for x in 0..size {
                    plot(target.address(i32::from(a.x) + x, i32::from(a.y) + y));
                }
            }
        }
        2 => line(target, cmd, b, plot),
        5 | 6 => rectangle(target, cmd, mode, rgb),
        _ => {}
    }
}
