//! Meter gradients span two packets with a shared bright edge. The
//! displayed fill follows the published meter, and colour uses live HP.
use super::{BLEND, CLOCK, Records, SLOT, start, triple};
use crate::actors::{fields, pilots};

pub fn panel(r: Records<'_>, colour: u32, at: [i32; 2], size: [i32; 2], translucent: bool) {
    let packet = start(r, if translucent { 0x3d } else { 0x35 });
    r.set_u8(packet.0 + BLEND, 1);
    triple(
        r,
        packet.colour(0),
        [
            (colour >> 8) as u8 & 124,
            (colour >> 3) as u8 & 124,
            (colour as u8 & 31) * 4,
        ],
    );
    packet.set_xy(r, 0, at);
    packet.set_xy(r, 1, size);
}

pub(super) fn icon(r: Records<'_>, index: i32, flash: bool, x: i32) {
    let packet = start(r, 0xbc);
    r.set_u8(packet.0 + BLEND, 1);
    let blink = flash && r.u8(CLOCK) & 0x40 != 0;
    triple(
        r,
        packet.colour(0),
        if blink { [0xc0, 0xa0, 0xa0] } else { [0x60; 3] },
    );
    for i in 0..4 {
        let right = i == 1 || i == 2;
        packet.set_xy(
            r,
            i,
            [
                8 * x + if right { 128 } else { 0 },
                8 * 236 - if i < 2 { 128 } else { 0 },
            ],
        );
    }
    packet.crop(r, [(index * 34 + 35) as u8, 1], [33, 33]);
    packet.sheet(r, 10);
    r.set_u8(packet.0 + SLOT, 10);
}

fn channel(value: i32, dim: bool) -> [u8; 2] {
    let divisor = if dim { 2 } else { 1 };
    [(value / 4 / divisor) as u8, (value / divisor) as u8]
}

fn bar(r: Records<'_>, x: i32, height: i32, rgb: [i32; 3], flash: bool) {
    const Y: i32 = 218;
    panel(r, 0x2000, [2 * x, 2 * Y - 96], [16, 96], true);
    let dim = flash && r.u32(CLOCK) & 128 != 0;
    let colours = rgb.map(|c| channel(c, dim));
    for side in 0..2 {
        let packet = start(r, 0x5c);
        r.set_u8(packet.0 + BLEND, 1);
        for i in 0..4 {
            let column = side + i32::from(i == 1 || i == 2);
            packet.set_xy(
                r,
                i,
                [
                    8 * x + 32 * column,
                    8 * Y - if i < 2 { 4 * height } else { 0 },
                ],
            );
            triple(
                r,
                packet.colour(i),
                colours.map(|c| c[usize::from(column == 1)]),
            );
        }
    }
    for (offset, width, dy) in [(4, 8, 96), (4, 8, 48), (4, 8, 2), (6, 4, 72), (6, 4, 24)] {
        panel(r, 0x7fff, [2 * x + offset, 2 * Y - dy], [width, 2], false);
    }
}

fn colour(current: i32, maximum: i32) -> [i32; 3] {
    let ratio = if maximum == 0 {
        0
    } else {
        (current << 16).wrapping_div(maximum)
    };
    [
        127 + (-63i32).wrapping_mul(ratio).wrapping_shr(16),
        31 + (96i32.wrapping_mul(ratio) >> 16),
        64i32.wrapping_mul(ratio) >> 16,
    ]
}
fn extent(product: u32) -> i32 {
    i32::from((product.wrapping_add(32768) >> 16) as i8)
}

pub(super) fn product(r: Records<'_>, player: u32) -> u32 {
    r.u32(player + 92).wrapping_mul(r.u32(player + 88))
}

pub(super) fn local(r: Records<'_>, actor: u32) {
    let player = super::player(r, actor);
    let warning = r.u8(player + 100) < 2;
    let height = extent(product(r, player)).max(0);
    if pilots::shielded(r, player) && r.u8(CLOCK) & 128 != 0 {
        bar(r, 2, height, [0, 64, 127], warning);
    } else {
        let rgb = colour(
            super::half(r, actor + fields::HEALTH).max(0),
            super::half(r, actor + fields::MAX_HEALTH),
        );
        bar(r, 5, height, rgb, warning);
    }
}

pub(super) fn opponent(r: Records<'_>, product: u32, current: i32, maximum: i32) {
    bar(
        r,
        307,
        extent(product),
        colour(current, maximum),
        current * 3 < maximum,
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn a_negative_peer_bar_keeps_the_signed_low_byte() {
        for n in 0..=u16::MAX {
            let width = extent(u32::from(n) << 16);
            assert_eq!(width, i32::from(n as i8));
            assert_eq!(width.max(0), i32::from((n as i8).max(0)));
        }
        assert_eq!(extent(300 * ((96 << 16) / 300)), 96);
        assert_eq!([32767, 32768].map(extent), [0, 1]);
        assert_eq!(colour(600, 600), [64, 127, 64]);
        assert_eq!(colour(300, 600), [95, 79, 32]);
        assert_eq!(colour(50, 0), [127, 31, 0]);
        assert_eq!(colour(-1, 600), [127, 30, -1]);
        assert_eq!(channel(31, false), [7, 31]);
        assert_eq!(channel(31, true), [3, 15]);
        assert_eq!(channel(-31, true), [(-3i8) as u8, (-15i8) as u8]);
    }
}
