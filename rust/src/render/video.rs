//! World screens use the current radio image. They share the model camera,
//! but their projected vertices and clipping flags belong to this draw.
#![forbid(unsafe_code)]
use super::{
    model,
    packet::{BLEND, COMMAND, FORMAT, PALETTE, PIXELS, Packet, SLOT},
    projection::{self, Clip, Frustum},
};
use crate::{
    actors::{
        Actor,
        interactions::screen::{POINTS, RADIUS, SIDES},
    },
    contacts::packed,
    records::Records,
    render::RENDERER,
    stream::portrait::RADIO_FRAME,
};

fn submit_tile(r: Records<'_>, palette: u32, tile: u8, vertices: [[i16; 3]; 4]) {
    let packet = Packet::allocate(r);
    r.set_u8(packet.0 + COMMAND, 0x84);
    r.set_u8(packet.0 + BLEND, 0);
    r.set_u8(packet.0 + FORMAT, 7);
    r.set_u32(packet.0 + PALETTE, palette);
    r.set_u8(packet.0 + SLOT, 13);
    r.set_u32(packet.0 + PIXELS, r.u32(RADIO_FRAME));
    let mut depth = 0;
    for (i, [x, y, z]) in vertices.into_iter().enumerate() {
        packet.set_xy(r, i as u32, [i32::from(x), i32::from(y)]);
        depth += i32::from(z);
    }
    r.set_u32(packet.0, ((depth >> 2) - 384) as u32);

    // In software the eight tiles share a single 256-pixel row. Its
    // last edge stops at 255 so it cannot wrap to the start of the row.
    let (left, top, right) = if r.u32(RENDERER) as i32 > 0 {
        let left = (tile % 2) * 32;
        (left, (tile / 2) * 12, left + 32)
    } else {
        let left = tile * 32;
        (left, 0, left.saturating_add(32))
    };
    let uv = [
        [left, top],
        [right, top],
        [right, top + 12],
        [left, top + 12],
    ];
    for (i, pair) in uv.into_iter().enumerate() {
        r.set_u16(packet.uv(i as u32), u16::from_le_bytes(pair));
    }
}

pub fn draw(r: Records<'_>, body: Actor, palette: impl FnOnce() -> u32) {
    if r.u32(RADIO_FRAME) == 0 {
        return;
    }
    let pose = model::camera(r, body.shape());
    let center = pose.origin.map(|v| i32::from((v >> 4) as i16));
    let radius = i32::from(r.u16(body.key() + RADIUS) as i16) << 4;
    if projection::clip(r, center, radius, Frustum::PackedVolume, |side| side) != Clip::Inside {
        return;
    }
    if r.u8(body.key() + SIDES) & 1 == 0 {
        let dot = center
            .into_iter()
            .zip(pose.basis[2])
            .fold(0i32, |sum, (a, b)| sum.wrapping_add(a.wrapping_mul(b)));
        if dot > 0 {
            return;
        }
    }

    let mut points: [[i16; 3]; 15] = core::array::from_fn(|i| {
        pose.packed_point(packed(r, body.key() + POINTS + 8 * i as u32))
            .map(|p| p as i16)
    });
    let mut masks = [0; 15];
    projection::project_slice(r, &mut points, &mut masks, 0);
    let palette = palette();
    for tile in 0..8 {
        let i = (tile / 2) * 3 + tile % 2;
        let corners = [i, i + 1, i + 4, i + 3];
        if corners.into_iter().fold(0, |mask, j| mask | masks[j]) == 192 {
            submit_tile(r, palette, tile as u8, corners.map(|j| points[j]));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{
        camera::VIEW,
        contacts::{store_basis, store_vector},
        geometry::{Pose, model_vector},
        records::fixture,
        render::packet::{BYTES, CURSOR},
    };

    #[test]
    fn screen_reads_a_snapshot_of_the_pose_at_packed_precision() {
        let full = Pose {
            basis: [[4096, 0, 0], [0, 4096, 0], [0, 0, 4096]],
            origin: [11, 22, 33],
        };
        let local = Pose {
            basis: full.basis.map(|column| column.map(|value| 16 * value)),
            origin: full.origin.map(|value| 16 * value),
        };
        let point = [4096, -2, 3];
        assert_eq!(full.model_point(point), [4107, 20, 36]);
        assert_eq!(model_vector(&local.basis, point), point);
        assert_eq!(local.packed_point(point), [4107, 20, 36]);
    }

    #[test]
    fn only_a_visible_side_samples_the_palette_and_submits_a_grid() {
        fixture(0x480000, 0xa0000, |r| {
            let at = 0x500000;
            let body = Actor::at(at).unwrap();
            let matrix = [[65536, 0, 0], [0, 65536, 0], [0, 0, 65536]];
            r.set_u32(VIEW, 0x503000);
            store_basis(r, 0x503000 + 40, matrix);
            store_basis(r, at + 44, matrix);
            store_vector(r, at + 80, [0, 0, 65536]);
            let first = 0x504000;
            r.set_u32(CURSOR, first);
            draw(r, body, || panic!());
            r.set_u32(RADIO_FRAME, 31);
            draw(r, body, || panic!());
            assert_eq!(r.u32(CURSOR), first);
            r.set_u8(at + SIDES, 1);
            for (renderer, right, bottom) in [(0, 255, 12), (1, 64, 48)] {
                r.set_u32(RENDERER, renderer);
                r.set_u32(CURSOR, first);
                draw(r, body, || 61);
                assert_eq!(r.u32(CURSOR), first + 8 * BYTES);
                let last = Packet(first + 7 * BYTES);
                assert_eq!(r.u32(last.0), 4096 - 384);
                assert_eq!(r.u16(last.uv(2)), u16::from_le_bytes([right, bottom]));
            }
        });
    }
}
