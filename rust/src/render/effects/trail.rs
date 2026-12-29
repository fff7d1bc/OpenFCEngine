//! Ribbons and thick beam rows share one projection buffer. Each
//! producer decides which joints to update. A rejected joint keeps
//! the screen offsets written by the previous producer.
use super::{Projection, camera, project_local, vector};
use crate::{
    camera::View,
    contacts::packed,
    geometry::{distance2, model_vector},
    records::Records,
    render::packet::Packet,
};

pub(super) const MASKS: u32 = 0x50e080;
const Y: u32 = 0x50e0c0;
const POINTS: u32 = 0x50e120;
const X: u32 = 0x50e280;

pub(super) fn point(i: u32) -> u32 {
    POINTS + 8 * i
}

pub(super) fn pack(r: Records<'_>, i: u32, local: bool, mut axis: impl FnMut(u32) -> i32) {
    for j in 0..3 {
        let origin = if local {
            0
        } else {
            View::eye_component(r, j) as i32
        };
        r.set_u16(point(i) + 2 * j, (axis(j).wrapping_sub(origin) >> 4) as u16);
    }
}

pub(super) fn project(r: Records<'_>, display: &impl Projection, pose: Option<u32>, count: u32) {
    let view = pose.map(|key| camera(r, vector(r, key + 36), Some(key)));
    let basis = View::rotation(r);
    for i in 0..count {
        let key = point(i);
        let source = packed(r, key);
        let projected = if let Some(view) = &view {
            project_local(view, source)
        } else {
            model_vector(&basis, source).map(|v| v as i16)
        };
        for (j, axis) in projected.into_iter().enumerate() {
            r.set_u16(key + 2 * j as u32, axis as u16);
        }
    }
    display.mesh(r, POINTS, MASKS, count);
}

pub(super) fn ratio(value: i32, divisor: i32) -> i32 {
    if divisor == 0 {
        value
    } else {
        value.wrapping_div(divisor)
    }
}

fn projected_width(radius: i32, depth: i16) -> i32 {
    ratio((radius >> 4) << 12, i32::from(depth)).max(3)
}

pub(super) fn offset(x: i32, y: i32, width: i32) -> [i32; 2] {
    let span = distance2(x, y);
    if span == 0 {
        return [0, 0];
    }
    let factor = ratio(width << 10, span);
    [x, y].map(|v| v.wrapping_mul(factor) >> 10)
}

fn normal(a: [u16; 2], b: [u16; 2]) -> [i32; 2] {
    [b[1].wrapping_sub(a[1]), a[0].wrapping_sub(b[0])].map(|d| i32::from(d as i16))
}

pub(super) fn joint(r: Records<'_>, i: u32, previous: u32, next: u32, radius: i32) {
    let a = point(previous);
    let b = point(next);
    let width = projected_width(radius, r.u16(a + 4) as i16);
    let xy = |p| [r.u16(p), r.u16(p + 2)];
    let [x, y] = normal(xy(a), xy(b));
    let [dx, dy] = offset(x, y, width);
    r.set_u16(X + 2 * i, dx as u16);
    r.set_u16(Y + 2 * i, dy as u16);
}

pub(super) fn thick(r: Records<'_>, i: u32) -> bool {
    r.u16(X + 2 * i) != 0 || r.u16(Y + 2 * i) != 0
}

fn depth(a: i16, b: i16) -> i16 {
    (((i32::from(a) + i32::from(b)) >> 1) - 256) as i16
}

pub(super) fn midpoint(r: Records<'_>, i: u32) -> u32 {
    depth(r.u16(point(i) + 4) as i16, r.u16(point(i + 1) + 4) as i16) as u32
}

pub(super) fn mask(r: Records<'_>, i: u32) -> u8 {
    r.u8(MASKS + i)
}

// Each producer supplies its winding and the sign of each width.
// A rejected face leaves its last XY values in the unused packet.
pub(super) fn vertices(r: Records<'_>, index: u32, corners: [(u32, i32); 4]) -> Option<Packet> {
    let packet = Packet::allocate(r);
    let mut visible = false;
    for (i, (sample, side)) in corners.into_iter().enumerate() {
        let j = index + sample;
        let key = point(j);
        let axis =
            |p, offset| (i32::from(r.u16(p)) + side * i32::from(r.u16(offset + 2 * j))) as i16;
        let x = axis(key, X);
        let y = axis(key + 2, Y);
        packet.set_xy(r, i as u32, [i32::from(x), i32::from(y)]);
        visible |= x < 2560 && y < 1920;
    }
    if !visible {
        r.set_u32(crate::render::packet::CURSOR, packet.0);
    }
    visible.then_some(packet)
}

pub(super) fn colour(r: Records<'_>, packet: Packet, index: u32, source: Option<u32>) {
    let dest = packet.colour(index) + 1;
    for i in 0..3 {
        r.set_u8(dest + i, source.map_or(0, |p| r.u8(p + i)));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn chords_narrow_before_projection_and_depth_narrows_after_the_bias() {
        for a in i16::MIN..=i16::MAX {
            for b in [i16::MIN, i16::MIN + 1, -1, 0, 1, i16::MAX] {
                let [x, y] = normal([a as u16, b as u16], [b as u16, (a / 2) as u16]);
                assert_eq!(x, i32::from((a / 2).wrapping_sub(b)));
                assert_eq!(y, i32::from(a.wrapping_sub(b)));
                let expected = (i32::from(a) + i32::from(b)).div_euclid(2) - 256;
                assert_eq!(depth(a, b), expected as i16);
            }
        }
        assert_eq!(projected_width(16, 4096), 3);
        assert_eq!(projected_width(160, 4096), 10);
        assert_eq!(offset(0, 0, 123), [0, 0]);
        assert_eq!(offset(1024, 0, 64), [64, 0]);
    }

    #[test]
    fn invisible_vertices_restore_only_the_cursor() {
        crate::records::fixture(0x500000, 0x20000, |r| {
            let key = 0x512000;
            let cursor = crate::render::packet::CURSOR;
            r.set_u32(cursor, key);
            r.set_u16(point(0), 2560);
            assert!(vertices(r, 0, [(0, 0); 4]).is_none());
            assert_eq!(r.u32(cursor), key);
            assert_eq!(r.u16(Packet(key).xy(3)), 2560);
            r.set_u16(point(0), u16::MAX);
            assert_eq!(vertices(r, 0, [(0, 0); 4]), Some(Packet(key)));
        });
    }
}
