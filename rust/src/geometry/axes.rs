//! World poses compose Y-X-Z. A model joint composes Z-Y-X. A lone
//! sine or cosine keeps its full precision even in a mixed rotation.
use super::{Basis, sincos};
use crate::records::Records;
use core::num::Wrapping;

pub fn world_axes(r: Records<'_>, yaw: i32, pitch: i32, roll: i32) -> Basis {
    axes(r, yaw, pitch, roll, false)
}

pub fn attachment_axes(r: Records<'_>, yaw: i32, pitch: i32, roll: i32) -> Basis {
    axes(r, yaw, pitch, roll, true)
}

fn axes(r: Records<'_>, yaw: i32, pitch: i32, roll: i32, joint: bool) -> Basis {
    const ONE: i32 = 1 << 16;
    let [y, x, z] = [yaw, pitch, roll].map(|a| a & 4095 != 0);
    let wave = |angle| {
        if angle & 4095 == 0 {
            (0, ONE)
        } else {
            sincos(r, angle as u16)
        }
    };
    let (sin_y, cos_y) = wave(yaw);
    let (sin_x, cos_x) = wave(pitch);
    let (sin_z, cos_z) = wave(roll);

    // Combine products and signs at 14 bits per factor before shifting
    // the whole term back to 16.16. Negating after rounding costs a unit.
    let [sy, cy, sx, cx, sz, cz] =
        [sin_y, cos_y, sin_x, cos_x, sin_z, cos_z].map(|v| Wrapping(v >> 2));
    let q = |product: Wrapping<i32>| product.0 >> 12;
    match (y, x, z) {
        (false, false, false) => [[ONE, 0, 0], [0, ONE, 0], [0, 0, ONE]],
        (true, false, false) => [[cos_y, 0, -sin_y], [0, ONE, 0], [sin_y, 0, cos_y]],
        (false, true, false) => [[ONE, 0, 0], [0, cos_x, sin_x], [0, -sin_x, cos_x]],
        (false, false, true) => [[cos_z, sin_z, 0], [-sin_z, cos_z, 0], [0, 0, ONE]],
        (true, true, false) => [
            [cos_y, 0, -sin_y],
            [q(sx * sy), cos_x, q(sx * cy)],
            [q(cx * sy), -sin_x, q(cx * cy)],
        ],
        (true, false, true) if joint => [
            [q(cz * cy), q(sz * cy), -sin_y],
            [-sin_z, cos_z, 0],
            [q(cz * sy), q(sz * sy), cos_y],
        ],
        (true, false, true) => [
            [q(cz * cy), sin_z, q(-cz * sy)],
            [q(-sz * cy), cos_z, q(sz * sy)],
            [sin_y, 0, cos_y],
        ],
        (false, true, true) if joint => [
            [cos_z, sin_z, 0],
            [q(-sz * cx), q(cz * cx), sin_x],
            [q(sz * sx), q(-cz * sx), cos_x],
        ],
        (false, true, true) => [
            [cos_z, q(sz * cx), q(sz * sx)],
            [-sin_z, q(cz * cx), q(cz * sx)],
            [0, -sin_x, cos_x],
        ],
        (true, true, true) if joint => {
            // In a triple product the intermediate value keeps 14 bits.
            let (a, b) = ((sx * sy) >> 14, (cx * sy) >> 14);
            [
                [q(cz * cy), q(sz * cy), -sin_y],
                [q(a * cz - sz * cx), q(a * sz + cz * cx), q(sx * cy)],
                [q(b * cz + sz * sx), q(b * sz - cz * sx), q(cx * cy)],
            ]
        }
        (true, true, true) => {
            let (a, b) = ((sz * sx) >> 14, (cz * sx) >> 14);
            [
                [q(cz * cy + a * sy), q(sz * cx), q(a * cy - cz * sy)],
                [q(b * sy - sz * cy), q(cz * cx), q(b * cy + sz * sy)],
                [q(cx * sy), -sin_x, q(cx * cy)],
            ]
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn only_a_roll_distinguishes_the_two_orders() {
        fixture(0x480000, 65536, |r| {
            const WAVE: u32 = 0x48b8c8;
            r.set_u16(WAVE + 2048, 32768);
            r.set_u16(WAVE + 2, 101);
            r.set_u16(WAVE + 2046, 32767);
            assert_eq!(world_axes(r, 4097, 0, 0)[0], [65534, 0, -202]);
            assert_eq!(world_axes(r, 1, 1, 0), attachment_axes(r, 1, 1, 0));
            assert_eq!(world_axes(r, 1, 0, 1)[0], [65528, 202, -200]);
            assert_eq!(attachment_axes(r, 1, 0, 1)[0], [65528, 199, -202]);
            assert_eq!(
                world_axes(r, 1024, 1024, 1024),
                [[65536, 0, 0], [0, 0, 65536], [0, -65536, 0]]
            );
            assert_eq!(
                attachment_axes(r, 1024, 1024, 1024),
                [[0, 0, -65536], [0, 65536, 0], [65536, 0, 0]]
            );
        });
    }
}
