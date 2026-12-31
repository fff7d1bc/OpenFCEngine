//! Shared world and tactical-map material binding. The map copies
//! coordinates before the texture. A world quad delays its fourth UV
//! until the bitmap fields have been written.
use crate::{
    records::Records,
    render::{
        material::{RGB_PALETTE, image},
        packet::{self, Packet},
    },
    terrain::{
        level::SHEETS,
        lighting::{BRIGHTNESS, SCROLL},
    },
};

pub(crate) const UV_SCRATCH: u32 = 0x4a3198;

fn scroll(r: Records<'_>, source: u32) -> u32 {
    let first = r.u16(source);
    let shift = r.u16(SCROLL);
    // Addition spans both bytes. Carry from U into V is intentional.
    r.set_u16(UV_SCRATCH, first.wrapping_add(shift));
    for i in [2, 4, 6] {
        r.set_u16(UV_SCRATCH + i, r.u16(source + i).wrapping_add(shift));
    }
    UV_SCRATCH
}

pub fn colour(packed: u16) -> [u8; 3] {
    let shift = 2 + (packed >> 15);
    [10, 5, 0].map(|i| (((packed >> i) & 31) << shift) as u8)
}

fn rgb(r: Records<'_>, packet: Packet, palette: u32, vertex: u32, index: u16) {
    let channels = colour(r.u16(palette + 2 * u32::from(index)));
    for (i, c) in channels.into_iter().enumerate() {
        r.set_u8(packet.colour(vertex) + 1 + i as u32, c);
    }
}

fn lights(r: Records<'_>, packet: Packet, tile: u32, quad: bool, kind: u16) {
    // Each axis wraps independently on the 16 × 16 light grid.
    let row = tile & 240;
    let column = tile & 15;
    let right = (tile + 1) & 15;
    let below = (tile + 16) & 240;
    let sample = |i, index| r.set_u8(packet.colour(i), r.u8(BRIGHTNESS + index));
    if quad {
        sample(0, tile);
        sample(1, row | right);
        sample(2, below | right);
        sample(3, below | column);
    } else {
        // A triangle samples its last corner before its middle one.
        sample(0, if kind == 1 { row | right } else { tile });
        sample(2, below | if kind == 3 { right } else { column });
        sample(1, right | if kind != 0 && kind != 3 { below } else { row });
    }
}

fn descriptor(r: Records<'_>, section: u32, command: u32) -> u32 {
    r.u32(section + 4) + ((command >> 21) & 0x7fe)
}

/// Glass and painted overlays can emit the same packet as an animated
/// floor. Check the original mesh and material before that detail is lost.
pub(super) fn scrolling_surface(r: Records<'_>, section: u32, command: u32) -> bool {
    const GRID: u16 = 0xc000; // styles 6 and 7, triangle and quad
    const BLEND: u16 = 0x1000;
    const SCROLL_UV: u16 = 0x0800;
    const FLOW: u16 = GRID | BLEND | SCROLL_UV;
    (command >> 15) & 127 <= crate::terrain::LAST_SURFACE
        && r.u16(descriptor(r, section, command)) & FLOW == FLOW
}

pub fn material(
    r: Records<'_>,
    packet: Packet,
    section: u32,
    command: u32,
    tile: u32,
    map: Option<&[u16; 8]>,
) {
    let material = descriptor(r, section, command);
    let mut uv = r.u32(section + 8) + (command & 0x7fe);
    if map.is_some() {
        r.set_u8(packet.0 + packet::BLEND, 1);
    }
    let word = r.u16(material);
    if word & 0x800 != 0 {
        uv = scroll(r, uv);
    }
    if let Some(xy) = map {
        for (i, &value) in xy.iter().enumerate() {
            r.set_u16(packet.0 + packet::XY + 2 * i as u32, value << 2);
        }
    }
    let sheet = r.u32(SHEETS + 4 * u32::from((word >> 8) & 7));
    let style = word >> 13;
    let quad = style & 1 != 0;
    let paired = style & !1;
    let count = 3 + u32::from(quad);
    for i in 0..if map.is_some() { count } else { 3 } {
        r.set_u16(packet.uv(i), r.u16(uv + 2 * i));
    }
    image(r, packet, sheet);
    if map.is_none() && quad {
        r.set_u16(packet.uv(3), r.u16(uv + 6));
    }
    let code = match paired {
        0 => 0xa3,
        4 => 0xd3,
        _ => 0xc3,
    };
    r.set_u8(
        packet.0 + packet::COMMAND,
        (code + u8::from(quad)) | ((word >> 9) as u8 & 8),
    );
    let offset = if paired == 4 { RGB_PALETTE } else { 0 };
    r.set_u32(
        packet.0 + packet::PALETTE,
        r.u32(sheet + 48).wrapping_add(offset),
    );
    match paired {
        0 => r.set_u8(packet.colour(0), word as u8 & !3),
        2 => {
            let levels = (u32::from(word) << 16) | u32::from(r.u16(material + 2));
            for i in 0..count {
                r.set_u8(packet.colour(i), ((levels >> (18 - 6 * i)) << 2) as u8);
            }
        }
        4 => {
            let palette = r.u32(section);
            rgb(r, packet, palette, 0, word & 255);
            let pair = r.u16(material + 2);
            rgb(r, packet, palette, 1, pair >> 8);
            rgb(r, packet, palette, 2, pair & 255);
            if quad {
                rgb(r, packet, palette, 3, r.u16(material + 4) >> 8);
            }
        }
        _ => lights(r, packet, tile, quad, word & 7),
    }
}
