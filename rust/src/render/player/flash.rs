//! Muzzle frame selection consumes one primary draw even if the flash
//! is clipped. Only an emitted strip contributes a light at its socket.
use super::Scene;
use crate::{
    actors::pilots::MUZZLE,
    camera::View,
    contacts::Shape,
    geometry::{Vec3, model_vector},
    mounts::{LEFT, MODEL_BYTES},
    records::Records,
    render::{
        effects::Light,
        material::RGB_PALETTE,
        packet::{self, Packet},
        projection,
    },
    terrain::level::SHEETS,
};
use core::array::from_fn;

const STYLE: u32 = 0x48c520;
const UV: u32 = STYLE + 16;
const FRAMES: u32 = 0x48c540;

fn texture(r: Records<'_>, packet: Packet) {
    let sheet = r.u8(STYLE + 20);
    let image = r.u32(SHEETS + 4 * u32::from(sheet));
    r.set_u32(
        packet.0 + packet::PALETTE,
        r.u32(image + 48).wrapping_add(RGB_PALETTE),
    );
    r.set_u8(
        packet.0 + packet::FORMAT,
        ((r.u32(image + 36) >> 16) & 15) as u8,
    );
    r.set_u32(packet.0 + packet::PIXELS, r.u32(image + 40));
    r.set_u8(packet.0 + packet::SLOT, sheet);
    for (i, offset) in [0, 3, 2, 3, 2, 1, 0, 1].into_iter().enumerate() {
        r.set_u8(packet.0 + packet::UV + i as u32, r.u8(UV + offset));
    }
}

fn corners(r: Records<'_>, packet: Packet, [start, end]: [[i16; 3]; 2]) {
    let [a, b] = [start, end].map(|[x, y, _]| [x, y].map(i32::from));
    let radii = [
        packet::radius(r.u32(STYLE + 8), start[2]),
        packet::radius(r.u32(STYLE + 12), end[2]),
    ];
    let [u, v] = packet::strip_offsets(a, b, radii);
    for (index, center, offset, sign) in [(0, a, u, 1), (1, a, u, -1), (2, b, v, -1), (3, b, v, 1)]
    {
        packet.set_xy(r, index, from_fn(|i| center[i] + sign * offset[i]));
    }
}

fn strip(r: Records<'_>, scene: &impl Scene, start: Vec3, end: Vec3) {
    let packet = Packet(r.u32(packet::CURSOR));
    let rotation = View::rotation(r);
    let mut points = [start, end].map(|point| {
        // The flash narrows *before* applying the view matrix. The
        // player beacons narrow afterwards and differ at long range.
        let packed = View::relative(r, point).map(|v| v >> 4);
        model_vector(&rotation, packed).map(|v| v as i16)
    });
    let mut masks = [0; 2];
    scene.points(r, &mut points, &mut masks);
    if (masks[0] | masks[1]) & 1 != 0 {
        return;
    }

    r.set_u32(packet::CURSOR, packet.0 + packet::BYTES);
    corners(r, packet, points);
    if !projection::intersects(r, packet, 4, 0) {
        // The slot is free again, but its four corners have changed.
        r.set_u32(packet::CURSOR, packet.0);
        return;
    }
    r.set_u8(packet.0 + packet::COMMAND, 0xdc);
    r.set_u8(packet.0 + packet::BLEND, 2);
    let first = r.u32(STYLE) & !255;
    let last = r.u32(STYLE + 4);
    for (i, value) in [first, first, last, last].into_iter().enumerate() {
        r.set_u32(packet.colour(i as u32), value);
    }
    texture(r, packet);
    let depth = ((i32::from(points[0][2]) + i32::from(points[1][2])) >> 1) - 200;
    r.set_u32(packet.0, depth as i16 as u32);
    scene.emit(Light::Flash, start, 0, r.u32(packet.colour(3)) & !255);
}

pub fn draw(r: Records<'_>, scene: &impl Scene, player: u32) {
    let selected = r.u8(player + MUZZLE) as i8;
    if selected < 0 {
        return;
    }
    let mount = Shape::at(player + LEFT + MODEL_BYTES * selected as u32);
    let start = scene.socket(r, mount, 0);
    let end = from_fn(|axis| {
        // Bits 4..27 of the forward column are a signed displacement.
        let value = r.u32(mount.key() + 28 + 4 * axis as u32);
        start[axis].wrapping_add(((value << 4) as i32) >> 8)
    });
    let column = scene.random() % 3;
    r.set_u32(UV, r.u32(FRAMES + 4 * column));
    strip(r, scene, start, end);
}
