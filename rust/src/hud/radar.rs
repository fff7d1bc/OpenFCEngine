//! Map coordinates, the authored marker table and the terrain bounds
//! all store the horizontal Z coordinate before the vertical X one.
use super::{
    BLEND, CAPTAIN, MARKERS, Records, SESSION, SESSION_MODE, SLOT, colour, half, panel, player,
    slot, start, triple,
};
use crate::{
    actors::pilots::MAP_OPEN,
    geometry::sincos,
    render::packet::{BYTES, Packet},
    terrain::GRID,
};

pub(super) const Z: u32 = 0x4a2c38;
pub(super) const X: u32 = 0x4a2c3c;
pub(super) const COS: u32 = 0x4a2c40;
pub(super) const SIN: u32 = 0x4a2c44;
pub(super) use crate::terrain::level::MAP_X as LOW_X;
pub(super) use crate::terrain::level::MAP_Z as LOW_Z;
pub(super) use crate::terrain::level::SCALE_X;
pub(super) use crate::terrain::level::SCALE_Z;
const RECTS: u32 = 0x48c5e0;

pub(super) enum Layer {
    Compass = 1,
    Map = 2,
    Radar = 4,
}

pub(super) fn markers(
    r: Records<'_>,
    actor: u32,
    layer: Layer,
    mut show: impl FnMut([i32; 2], u8),
) {
    let table = r.u32(player(r, actor) + MARKERS);
    if table == 0 {
        return;
    }
    let mut modes = r.u32(table + 164);
    let flag = layer as u32;
    for i in 0..8 {
        if modes & flag != 0 {
            let at = table + 176 + 4 * i;
            show(
                [half(r, at) << 9, half(r, at + 2) << 9],
                r.u8(table + 168 + i),
            );
        }
        modes >>= 3;
    }
}

fn coarse(z: i32, x: i32) -> i32 {
    let (a, b) = (z.wrapping_abs(), x.wrapping_abs());
    let q = (a.min(b) << 5).checked_div(a.max(b)).unwrap_or(0);
    let angle = if a < b { 64i32.wrapping_sub(q) } else { q };
    let angle = if z < 0 {
        128i32.wrapping_sub(angle)
    } else {
        angle
    };
    if x >= 0 {
        return angle;
    }
    // Quadrant three ends at -128, including the negative axis.
    angle.wrapping_neg()
}

pub fn map(r: Records<'_>, [z, x]: [i32; 2]) -> [i32; 2] {
    if r.u32(GRID) == 0 {
        return [0; 2];
    }
    let value = |axis: i32, low, scale| {
        let delta = axis.wrapping_sub(r.u32(low) as i32);
        (delta
            .wrapping_mul((r.u32(scale) as i32) >> 8)
            .wrapping_add(0x800000)
            >> 24)
            .clamp(0, 53)
    };
    [value(z, LOW_Z, SCALE_Z), value(x, LOW_X, SCALE_X)]
}

pub(super) fn square(r: Records<'_>, [z, x]: [i32; 2], offset: i32, rgb: u32) {
    let packet = start(r, 0x35);
    r.set_u32(packet.colour(0), rgb);
    packet.set_xy(r, 0, [2 * (z + offset) + 6, 2 * x + 6]);
    packet.set_xy(r, 1, [4; 2]);
}

fn textured(r: Records<'_>, offset: i32) {
    let packet = start(r, 0x8c);
    r.set_u8(packet.0 + BLEND, 1);
    let left = offset * 8 + 16;
    for i in 0..4 {
        packet.set_xy(
            r,
            i,
            [
                left + if i == 1 || i == 2 { 448 } else { 0 },
                if i < 2 { 16 } else { 464 },
            ],
        );
    }
    packet.crop(r, [142, 1], [113, 113]);
    packet.sheet(r, 10);
    r.set_u8(packet.0 + SLOT, 10);
    // The second submission carries the unused packet fields too.
    let copy = Packet::allocate(r);
    r.copy(packet.0, copy.0, BYTES as usize);
}

fn flat(r: Records<'_>, offset: i32) {
    for i in 0..5 {
        let packet = start(r, 0x3d);
        r.set_u8(packet.0 + BLEND, 1);
        triple(
            r,
            packet.colour(0),
            if i == 4 { [16, 24, 40] } else { [64, 40, 0] },
        );
        for j in 0..4 {
            let value = i32::from(r.u16(RECTS + 8 * i + 2 * j));
            r.set_u16(
                packet.xy(0) + 2 * j,
                (2 * (value + if j == 0 { offset } else { 0 })) as u16,
            );
        }
    }
}

fn units(r: Records<'_>, actor: u32, offset: i32) {
    let mark = |unit| {
        let [z, x] = map(r, [r.u32(unit + 88) as i32, r.u32(unit + 80) as i32]);
        panel(r, 65535, [2 * (z + offset) + 6, 2 * x + 6], [4; 2], false);
    };
    for i in 0..2 {
        let unit = r.player_key(i);
        if unit == 0 {
            break;
        }
        if r.u8(unit + 36) & 32 == 0 {
            mark(unit);
        }
    }
    let captain = r.u32(CAPTAIN);
    if captain != 0 && r.u32(r.u32(SESSION) + SESSION_MODE) == 1 {
        mark(captain);
    }
    markers(r, actor, Layer::Map, |p, style| {
        square(r, map(r, p), offset, colour(r, style))
    });
}

pub fn draw(r: Records<'_>, actor: u32, position: u32, direction: u32) {
    r.set_u32(X, r.u32(position));
    r.set_u32(Z, r.u32(position + 8));
    let heading = coarse(r.u32(direction + 8) as i32, r.u32(direction) as i32);
    let phase = (-1024i32).wrapping_sub(heading << 4);
    let (sin, cos) = sincos(r, phase as u16);
    r.set_u32(SIN, sin as u32);
    r.set_u32(COS, cos as u32);
    let offset = if slot(r, actor) == 1 && super::half_screen(r) {
        100
    } else {
        0
    };
    let overview = || r.u8(player(r, actor) + MAP_OPEN) != 0;
    if overview() {
        flat(r, offset);
    } else {
        textured(r, offset);
    }
    if overview() {
        units(r, actor, offset);
    } else if r.u8(actor + 36) & 16 != 0 {
        panel(r, 65535, [58, 58], [4, 4], false);
    }
}
