//! The compass uses a square exclusion area. The radar then narrows
//! the plotted positions to a circle and applies its own blink gate.
use super::{
    BLEND, CLOCK, COMMAND, FORMAT, PLAYER_COUNT, Packet, Records, SESSION, SESSION_MODE, SLOT,
    colour, half, player,
    radar::{self, Layer},
    slot, start,
};
use crate::{
    actors::active::{self, Extent},
    camera::View,
    contacts::{Shape, vector},
    geometry::{Vec3, distance2, heading, model_vector, product, sincos},
    render::{effects::Projection, line},
    terrain,
};

const SHAPE: u32 = 0x48c5d0;
const MIDDLE: i32 = 0x1e0000;
const LIMIT: i32 = 0x25555;

fn pointer(r: Records<'_>, center: i32, phase: i32, rgb: u32, arrow: bool) {
    let (sin, cos) = sincos(r, phase as u16);
    let packet = start(r, if arrow { 0x33 } else { 0x32 });
    r.set_u32(packet.colour(0), rgb);
    for i in 0..if arrow { 3 } else { 2 } {
        let [x, y] = if arrow {
            [half(r, SHAPE + 4 * i), half(r, SHAPE + 4 * i + 2)]
        } else {
            [24 + 6 * i as i32, 0]
        };
        let dx = cos.wrapping_mul(x).wrapping_sub(sin.wrapping_mul(y));
        let dy = sin.wrapping_mul(x).wrapping_add(cos.wrapping_mul(y));
        packet.set_xy(
            r,
            i,
            [center.wrapping_add(dx) >> 13, MIDDLE.wrapping_add(dy) >> 13],
        );
    }
}
fn bearing(r: Records<'_>, actor: u32, [z, x]: [i32; 2]) -> Option<i32> {
    let dz = z.wrapping_sub(r.u32(actor + 88) as i32);
    let dx = x.wrapping_sub(r.u32(actor + 80) as i32);
    (dz.wrapping_abs() > 8192 || dx.wrapping_abs() > 8192)
        .then(|| (heading(r, dz, dx) >> 12) - half(r, actor + 176) - 1024)
}

fn compass(r: Records<'_>, actor: u32) {
    let center = if slot(r, actor) == 1 && super::half_screen(r) {
        0x820000
    } else {
        MIDDLE
    };
    pointer(r, center, -2048 - half(r, actor + 176), 0xf8f8f800, false);
    if r.u32(PLAYER_COUNT) as i32 > 1 && r.u32(r.u32(SESSION) + SESSION_MODE) == 0 {
        let index = i32::from(slot(r, actor) as i8);
        let other = r.player_key((1 - index) as u32);
        if let Some(angle) = bearing(
            r,
            actor,
            [r.u32(other + 88) as i32, r.u32(other + 80) as i32],
        ) {
            pointer(r, center, angle, 0xf80000, false);
        }
    }
    if r.u32(CLOCK) & 0x180 != 0 {
        radar::markers(r, actor, Layer::Compass, |pos, style| {
            if let Some(angle) = bearing(r, actor, pos) {
                pointer(r, center, angle, colour(r, style), true);
            }
        });
    }
}
fn mark(r: Records<'_>, [z, x]: [i32; 2], style: u8, offset: i32, blink: bool) {
    if style & 31 >= 23 && !blink {
        return;
    }
    let dz = z.wrapping_sub(r.u32(radar::Z) as i32);
    let dx = x.wrapping_sub(r.u32(radar::X) as i32);
    if dz.wrapping_abs() > LIMIT || dx.wrapping_abs() > LIMIT || distance2(dx, dz) > LIMIT {
        return;
    }
    let sin = r.u32(radar::SIN) as i32;
    let cos = r.u32(radar::COS) as i32;
    let plot = |v: i32| v.wrapping_add(v >> 1) >> 12;
    let y = plot(product(dz, sin).wrapping_add(product(dx, cos)));
    let x = plot(product(dz, cos).wrapping_sub(product(dx, sin))) + 2 * offset;
    let packet = Packet::allocate(r);
    r.set_u32(packet.colour(0), colour(r, style));
    r.set_u32(packet.0, 0);
    let shape: &[[i32; 2]] = match style >> 5 {
        0 => {
            r.set_u8(packet.0 + COMMAND, 0xbd);
            r.set_u8(packet.0 + BLEND, 1);
            packet.set_xy(r, 0, [x + 53, y + 58]);
            packet.sheet(r, 9);
            r.set_u8(packet.0 + SLOT, 9);
            r.set_u32(packet.uv(0), u32::from_le_bytes([128, 201, 3, 3]));
            return;
        }
        1 => &[[56, 56], [64, 64], [48, 64]],
        _ => &[[56, 54], [62, 60], [56, 66], [50, 60]],
    };
    r.set_u8(packet.0 + COMMAND, shape.len() as u8);
    for (i, [u, v]) in shape.iter().enumerate() {
        packet.set_xy(r, i as u32, [4 * (x + u), 4 * (y + v)]);
    }
}

pub(super) fn map(r: Records<'_>, actor: u32) {
    compass(r, actor);
    let offset = if slot(r, actor) == 1 && super::half_screen(r) {
        102
    } else {
        2
    };
    let blink = r.u32(CLOCK) & 128 != 0;
    for unit in active::participants(r, Extent::Initial) {
        let unit = unit.key();
        let style = r.u8(unit + 35);
        if style != 0 && r.u8(unit + 36) & 0x30 == 0 {
            mark(
                r,
                [r.u32(unit + 88) as i32, r.u32(unit + 80) as i32],
                style,
                offset,
                blink,
            );
        }
    }
    radar::markers(r, actor, Layer::Radar, |p, style| {
        mark(r, p, style, offset, blink)
    });
}

fn sight(r: Records<'_>, screen: &impl Projection, positions: [Vec3; 3]) {
    let camera = View::rotation(r);
    let mut points = positions.map(|v| {
        let relative = core::array::from_fn(|i| {
            v[i].wrapping_sub(View::eye_component(r, i as u32) as i32) >> 4
        });
        model_vector(&camera, relative).map(|p| p as i16)
    });
    let mut masks = [0; 3];
    screen.points(r, &mut points, &mut masks);
    if masks[2] & 1 != 0 {
        return;
    }
    // The logical split camera is centered at x=160. Move the projected
    // endpoints together with the world before clipping the displayed ray.
    if crate::render::wide::pilot_view(r) == crate::render::wide::PilotView::Selected {
        for point in &mut points {
            point[0] = point[0].saturating_add(640);
        }
    }
    let sprite = start(r, 0x8d);
    r.set_u8(sprite.0 + BLEND, 1);
    r.set_u32(sprite.uv(0), u32::from_le_bytes([0, 0xd2, 16, 16]));
    sprite.set_xy(
        r,
        0,
        [points[2][0], points[2][1]].map(|v| (i32::from(v) >> 2) - 16),
    );
    sprite.sheet(r, 8);
    r.set_u8(sprite.0 + SLOT, 8);
    r.set_u8(sprite.0 + FORMAT, 7);
    let mut a = [points[0][0], points[0][1]];
    let mut b = [points[1][0], points[1][1]];
    if line::clip(&mut a, &mut b, super::half_screen(r)) {
        let packet = Packet::allocate(r);
        r.set_u8(packet.0 + COMMAND, 0x3a);
        r.set_u8(packet.0 + BLEND, 2);
        r.set_u32(packet.0, points[0][2].min(points[1][2]).max(1024) as u32);
        packet.set_xy(r, 0, a.map(i32::from));
        packet.set_xy(r, 1, b.map(i32::from));
        r.set_u32(packet.colour(0), 0x2000);
    }
}

pub(super) fn reticle(r: Records<'_>, screen: &impl Projection, actor: u32) {
    let target = r.u32(player(r, actor) + 108);
    if target == 0 || r.u32(actor + 36) & (1 << 24) != 0 {
        return;
    }
    let aim = vector(r, target + 92);
    let muzzle = Shape::at(r.u32(actor + 220) + 40).socket(r, 0);
    // The sprite follows the intended target even if a wall stops the line.
    let impact = terrain::beam(r, muzzle, aim)
        .filter(|hit| hit.surface != 0)
        .map_or(aim, |hit| hit.point);
    sight(r, screen, [muzzle, impact, aim]);
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::render::projection::SPLIT;
    use crate::{
        camera::VIEW,
        records::fixture,
        render::packet::{BYTES, CURSOR},
        terrain::level::SHEETS,
    };
    struct Screen(u8);
    impl Projection for Screen {
        fn points(&self, _: Records<'_>, points: &mut [[i16; 3]], masks: &mut [u8]) {
            points.copy_from_slice(&[[100, 300, 1200], [1300, 300, 750], [-3, 409, 6000]]);
            masks.copy_from_slice(&[0, 1, self.0]);
        }
        fn mesh(&self, _: Records<'_>, _: u32, _: u32, _: u32) {
            unreachable!()
        }
    }
    #[test]
    fn only_a_hidden_target_suppresses_the_marker_and_impact_line() {
        fixture(0x480000, 0xa0000, |r| {
            let at = 0x500000;
            r.set_u32(VIEW, 0x501000);
            r.set_u32(SHEETS + 8 * 4, 0x502000);
            r.set_u8(SPLIT, 1);
            r.set_u32(CURSOR, at);
            sight(r, &Screen(1), [[0; 3]; 3]);
            assert_eq!(r.u32(CURSOR), at);
            sight(r, &Screen(2), [[0; 3]; 3]);
            assert_eq!(r.u32(CURSOR), at + 2 * BYTES);
            assert_eq!(r.u16(Packet(at).xy(0)) as i16, -17);
            assert_eq!(r.u16(Packet(at).xy(0) + 2), 86);
            assert_eq!(r.u32(at + BYTES), 1024);
            assert_eq!(r.u16(Packet(at + BYTES).xy(1)), 1279);

            use crate::{
                mission::phase::{PHASE, PLAY},
                render::packet::VIEW_INDEX,
            };
            r.set_u32(PHASE, PLAY);
            r.set_u32(PLAYER_COUNT, 2);
            r.set_local(Some(1), None);
            r.set_u32(VIEW_INDEX, 1);
            r.set_u32(CURSOR, at);
            sight(r, &Screen(2), [[0; 3]; 3]);
            assert_eq!(r.u16(Packet(at).xy(0)), 143);
            assert_eq!(r.u16(Packet(at + BYTES).xy(0)), 740);
            assert_eq!(r.u16(Packet(at + BYTES).xy(1)), 1940);
        });
    }
    #[test]
    fn bearings_use_a_square_and_each_colour_has_the_same_blink_gate() {
        fixture(0x480000, 0xa0000, |r| {
            assert_eq!(bearing(r, 0x500000, [8192, -8192]), None);
            assert!(bearing(r, 0x500000, [8193, 0]).is_some());
            assert!(bearing(r, 0x500000, [0, -8193]).is_some());
            r.set_u32(SHEETS + 9 * 4, 0x502000);
            r.set_u32(radar::COS, 65536);
            for style in 0..=u8::MAX {
                for blink in [false, true] {
                    let at = 0x501000;
                    r.set_u32(CURSOR, at);
                    mark(r, [8192, -1], style, 0, blink);
                    assert_eq!(r.u32(CURSOR) > at, blink || style & 31 < 23);
                    if style == 1 {
                        assert_eq!(r.u16(Packet(at).xy(0)), 56);
                        assert_eq!(r.u16(Packet(at).xy(0) + 2), 57);
                    }
                }
            }
        });
    }
}
