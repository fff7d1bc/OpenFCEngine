//! Clip and emit one primitive. A rejected face consumes no slot. Fans
//! publish their own commands and never receive the mesh material.
use super::Output;
use crate::{
    contacts::packed,
    mission::level::{MODEL_CLIP, MODEL_POINTS},
    records::Records,
    render::glow::Glow,
    render::packet::{self, Packet},
};
use core::array::from_fn;

use crate::catalogue::models::command::Primitive;

impl Primitive {
    fn visible(self, mask: u8) -> bool {
        // Polygon corners can supply the two inside bits independently.
        match self {
            Self::Triangle | Self::Quad => mask == 0xc0,
            _ => mask & 1 == 0,
        }
    }
}

fn signed(r: Records<'_>, key: u32) -> i32 {
    i32::from(r.u16(key) as i16)
}

fn xy(r: Records<'_>, point: u32) -> [i32; 2] {
    [signed(r, point), signed(r, point + 2)]
}

fn polygon(
    r: Records<'_>,
    output: &mut impl Output,
    command: u32,
    points: &[u32],
    bias: i32,
) -> Option<Packet> {
    let last = points.len() - 1;
    let [a, b, end] = [points[0], points[1], points[last]].map(|p| r.u32(p));
    if packet::backface(a, b, end) {
        return None;
    }
    let packet = Packet::allocate(r);
    r.set_u32(packet.xy(0), a);
    r.set_u32(packet.xy(1), b);
    r.set_u32(packet.xy(last as u32), end);
    // For a quad the third load follows these stores, even on overlap.
    if last == 3 {
        r.set_u32(packet.xy(2), r.u32(points[2]));
    }
    let depths = [points[0], points[1], points[2], points[last]].map(|key| signed(r, key + 4));
    output.face(packet, depths, bias);
    r.set_u32(
        packet.0,
        (packet::polygon_depth(points.len() as u32, depths) - bias) as u32,
    );
    r.set_u8(packet.0 + packet::COMMAND, r.u8(command));
    Some(packet)
}

fn extent(r: Records<'_>, parameters: u32, index: u8) -> i32 {
    signed(r, parameters + 4 + 2 * u32::from(index))
}

fn radius(r: Records<'_>, parameters: u32, field: u32, depth: i32) -> i32 {
    let size = extent(r, parameters, r.u8(field));
    if depth == 0 {
        0
    } else {
        packet::radius(size as u32, depth as i16)
    }
}

fn billboard(
    r: Records<'_>,
    packet: Packet,
    point: u32,
    command: u32,
    parameters: u32,
    bias: i32,
    rectangle: bool,
) {
    let depth = signed(r, point + 4);
    let [x, y] = xy(r, point);
    r.set_u32(packet.0, (depth - bias) as u32);
    let rx = radius(r, parameters, command + 6, depth);
    let ry = if rectangle {
        radius(r, parameters, command + 7, depth)
    } else {
        rx
    };
    for (i, p) in [
        [x - rx, y - ry],
        [x + rx, y - ry],
        [x + rx, y + ry],
        [x - rx, y + ry],
    ]
    .into_iter()
    .enumerate()
    {
        packet.set_xy(r, i as u32, p);
    }
}

fn strip(
    r: Records<'_>,
    packet: Packet,
    [a, b]: [u32; 2],
    command: u32,
    parameters: u32,
    bias: i32,
) {
    let [za, zb] = [a, b].map(|point| signed(r, point + 4));
    let radii = [
        radius(r, parameters, command + 6, za),
        radius(r, parameters, command + 7, zb),
    ];
    r.set_u32(packet.0, ((za + zb) / 2 - bias) as u32);
    let [first, last] = packet::strip_offsets(xy(r, a), xy(r, b), radii);
    for (point, start, delta, sign) in [(a, 0, first, 1), (b, 2, last, -1)] {
        for (i, value) in delta.into_iter().enumerate() {
            let field = 2 * i as u32;
            let offset = (value * sign) as u16;
            r.set_u16(
                packet.xy(start) + field,
                r.u16(point + field).wrapping_add(offset),
            );
            r.set_u16(
                packet.xy(start + 1) + field,
                r.u16(point + field).wrapping_sub(offset),
            );
        }
    }
}

pub(super) fn emit(
    r: Records<'_>,
    output: &mut impl Output,
    command: u32,
    parameters: u32,
    bias: i32,
) -> Option<Packet> {
    if !output.room(r) {
        return None;
    }
    let base = r.u32(MODEL_POINTS);
    let word = r.u32(command);
    let primitive = Primitive::read(word)?;
    let clips = r.u32(MODEL_CLIP);
    let index = |i: u32| u32::from(r.u8(command + 4 + i));
    let mut codes = 0;
    let mut points = [0; 4];
    let selected = &mut points[..primitive.count()];
    for (i, point) in selected.iter_mut().enumerate() {
        let vertex = index(i as u32);
        codes |= r.u8(clips + vertex);
        *point = base + 8 * vertex;
    }
    if !primitive.visible(codes) {
        return None;
    }
    match primitive {
        Primitive::Triangle | Primitive::Quad => {
            return polygon(r, output, command, selected, bias);
        }
        Primitive::Fan => {
            let fan = Glow {
                star: false,
                primary: r.u32(command + 4),
                secondary: r.u32(command + 8),
                cap: word >> 16,
                size: extent(r, parameters, r.u8(command + 8)) as u32,
                bias: bias as u32,
                phase: 0,
            };
            if output.fan_room(fan.cap) {
                fan.draw(r, packed(r, selected[0]).map(|v| v as i16));
            }
            return None;
        }
        _ => {}
    }
    let packet = Packet::allocate(r);
    r.set_u8(packet.0 + packet::COMMAND, r.u8(command));
    // The packet command can overlap the index bytes. Reload them.
    let point = |i: usize| base + 8 * index(i as u32);
    if primitive == Primitive::Strip {
        strip(r, packet, from_fn(point), command, parameters, bias);
    } else {
        billboard(
            r,
            packet,
            point(0),
            command,
            parameters,
            bias,
            primitive == Primitive::Rectangle,
        );
    }
    Some(packet)
}

#[test]
fn strips_quantize_both_ends_before_resolving_the_axis() {
    // Includes both sides of the metric's change at 2:1, and opposite
    // corners of the entire signed halfword display.
    let samples = [
        (0, 0, 0),
        (8, 0, 8),
        (8, 4, 9),
        (8, 5, 8),
        (8, 8, 11),
        (640, 480, 810),
        (65535, 65535, 92670),
        (65535, 32767, 73215),
    ];
    let radii: [i32; 8] = [0, 7, -11, 32767, -32768, 2097151, -2097152, 134213632];
    for (dx, dy, length) in samples {
        for direction in 0..8 {
            let (mut x, mut y) = if direction & 1 != 0 {
                (dy, dx)
            } else {
                (dx, dy)
            };
            if direction & 2 != 0 {
                x = -x;
            }
            if direction & 4 != 0 {
                y = -y;
            }
            let [u, v] = [x, y].map(|span| if span < 0 { 32767 } else { -32768 });
            for i in 0..radii.len() {
                let pair = [radii[i], radii[(i + 1) % radii.len()]];
                let expected = pair.map(|radius| {
                    let numerator = (1024 * i64::from(radius)) as i32;
                    let scale = i64::from(numerator).checked_div(length).unwrap_or(0);
                    [y, -x].map(|axis| ((i64::from(axis) * scale) as i32).div_euclid(1024))
                });
                assert_eq!(
                    packet::strip_offsets([u, v], [u + x, v + y], pair),
                    expected
                );
            }
        }
    }
}
