//! A cooperative partner outside the shared camera span gets a marker.
//! The quad shaft and three arrowhead triangles share seven points.
use super::{BLEND, Scene};
use crate::{
    actors::{Actor, PLAYER_COUNT, SESSION, SESSION_MODE, pilots::INDEX},
    contacts::{ORIGIN, packed, vector},
    geometry::{Pose, attachment_axes, heading, rotate},
    records::Records,
    render::{
        effects::camera,
        packet::{self, Packet},
        projection::{self, Clip, Frustum},
    },
};
use core::array::from_fn;

use crate::movement::drive::SEPARATION;
const MIN_SPAN: i32 = 0x1a000;
const ARROW: u32 = 0x48c4e8;

fn color(intensity: i32) -> u32 {
    // The limit is unsigned. A negative wrapped intensity saturates.
    (((intensity << 7) >> 16) as u32).min(127) << 16
}

fn height(blend: u32) -> i32 {
    let offset = (-358i32).wrapping_mul(blend as i32);
    0x27c0 + ((offset >> 12) & !15)
}

fn emit(r: Records<'_>, points: [[i16; 3]; 7], intensity: i32) {
    let depth = (i32::from(points[0][2]) + i32::from(points[1][2])) / 2 - 256;
    let faces: &[&[usize]] = &[&[0, 1, 2, 3], &[4, 0, 5], &[5, 0, 1], &[5, 1, 6]];
    for face in faces {
        let packet = Packet::allocate(r);
        r.set_u32(packet.0, depth as u32);
        r.set_u8(packet.0 + packet::COMMAND, 0x38 + face.len() as u8);
        r.set_u8(packet.0 + packet::BLEND, 2);
        r.set_u32(packet.colour(0), color(intensity));
        for (i, &index) in face.iter().enumerate() {
            let [x, y, _] = points[index];
            packet.set_xy(r, i as u32, [x, y].map(i32::from));
        }
    }
}

pub fn draw(r: Records<'_>, scene: &impl Scene, pilot: Actor, player: u32) {
    if r.u32(PLAYER_COUNT) as i32 <= 1 || r.u32(r.u32(SESSION) + SESSION_MODE) != 0 {
        return;
    }
    let span = r.u32(SEPARATION) as i32;
    if span < MIN_SPAN {
        return;
    }
    let intensity = ((span - MIN_SPAN) << 8) / 192;
    if intensity == 0 {
        return;
    }

    let slot = i32::from(r.u8(player + INDEX) as i8);
    let peer = r.player_key((1 - slot) as u32);
    let mut center = vector(r, pilot.shape().key() + ORIGIN);
    center[1] = center[1].wrapping_add(height(r.u32(player + BLEND)));
    let dx = (r.u32(peer + 80) as i32).wrapping_sub(center[0]);
    let dz = (r.u32(peer + 88) as i32).wrapping_sub(center[2]);
    let yaw = heading(r, dz, dx) >> 12;

    let view = camera(r, center, None);
    let pose = Pose {
        basis: attachment_axes(r, yaw, 0, 0).map(|axis| rotate(&view.basis, axis)),
        origin: view.origin,
    };
    let mut points = from_fn(|i| {
        pose.packed_point(packed(r, ARROW + 8 * i as u32))
            .map(|v| v as i16)
    });
    if projection::clip(
        r,
        points[0].map(i32::from),
        1024,
        Frustum::PackedVolume,
        |x| x,
    ) == Clip::Inside
    {
        scene.points(r, &mut points, &mut [0; 7]);
        emit(r, points, intensity);
    }
}
