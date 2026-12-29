//! A ring is either a projected dome or a short arc reflected through
//! the selected octants. A doubled band shares its middle two vertices.
use super::{Projection, basis, camera, dome, in_range, project_local, vector};
use crate::{
    effects::{
        ATTACHMENT, DEFER, FLAGS, POLICY, POSE, WIDTH, pose,
        ring::{
            BAND_WIDTH, COLOR, CONE, DIVISIONS, DOME, DOUBLE, HALF_ARC, OPTIONS, SPHERICAL,
            TEXTURED, TILE_HEIGHT, TILE_WIDTH, U, V,
        },
    },
    geometry::{Vec3, sincos},
    records::Records,
    render::packet::{BLEND, COMMAND, FORMAT, PALETTE, PIXELS, Packet, SLOT},
    terrain::level::SHEETS,
};

const ADDITIVE: u16 = 4;
const BRIGHT: u16 = 8;
const SCREEN_ALIGNED: u16 = 32;
const FLIPS: u32 = 0x48b780;
const BANDS: [[usize; 4]; 2] = [[0, 1, 2, 3], [5, 2, 1, 4]];
type Points = [[i16; 3]; 6];

fn texture(r: Records<'_>, ring: u32, packet: Packet) {
    let sheet = r.u32(SHEETS + 4 * 5);
    r.set_u32(packet.0 + PALETTE, r.u32(sheet + 48).wrapping_add(0x4000));
    r.set_u8(packet.0 + FORMAT, (r.u32(sheet + 36) >> 16) as u8 & 15);
    r.set_u8(packet.0 + SLOT, 5);
    r.set_u32(packet.0 + PIXELS, r.u32(sheet + 40));
    r.set_u8(packet.0 + COMMAND, 0xac);
    let u = r.u8(ring + U);
    let v = r.u8(ring + V);
    let right = u.wrapping_add(r.u8(ring + TILE_WIDTH)).wrapping_sub(1);
    let bottom = v.wrapping_add(r.u8(ring + TILE_HEIGHT)).wrapping_sub(1);
    for i in 0..4 {
        r.set_u8(packet.uv(i), if i < 2 { right } else { u });
        r.set_u8(packet.uv(i) + 1, if i == 0 || i == 3 { v } else { bottom });
    }
    r.set_u8(packet.colour(0), 64);
}

fn strip(
    r: Records<'_>,
    display: &impl Projection,
    ring: u32,
    flags: u16,
    segments: i32,
    mut points: Points,
) {
    let mut codes = [0; 6];
    let double = flags & DOUBLE != 0;
    let count = if double { 6 } else { 4 };
    display.points(r, &mut points[..count], &mut codes[..count]);
    if codes.into_iter().fold(0, |mask, code| mask | code) != 0xc0 {
        return;
    }
    let bands = &BANDS[..if double { 2 } else { 1 }];
    let vertices = |packet: Packet, indices: [usize; 4]| {
        for (i, index) in indices.into_iter().enumerate() {
            let [x, y, _] = points[index];
            packet.set_xy(r, i as u32, [i32::from(x), i32::from(y)]);
        }
    };
    if flags & TEXTURED != 0 {
        // The inner textured band sorts at the segment count. Only the
        // outer band uses the mean projected depth of its own corners.
        for (i, &indices) in bands.iter().enumerate() {
            let packet = Packet::allocate(r);
            texture(r, ring, packet);
            vertices(packet, indices);
            let depth = if i == 0 {
                segments
            } else {
                let sum: i32 = indices.into_iter().map(|j| i32::from(points[j][2])).sum();
                (sum >> 2) - 256
            };
            r.set_u32(packet.0, depth as u32);
        }
        return;
    }
    let depth = points[..count]
        .iter()
        .map(|p| p[2])
        .min()
        .unwrap()
        .wrapping_sub(256);
    let additive = flags & ADDITIVE != 0;
    let mask = if additive { 0xffffff00 } else { u32::MAX };
    let inner = r.u32(ring + COLOR - 1) & mask;
    let rim = r.u32(ring + COLOR + 3) & mask;
    for &indices in bands {
        let packet = Packet::allocate(r);
        r.set_u8(
            packet.0 + COMMAND,
            if flags & (ADDITIVE | BRIGHT) != 0 {
                0x5c
            } else {
                0x54
            },
        );
        r.set_u8(packet.0 + BLEND, if additive { 2 } else { 1 });
        r.set_u8(packet.0 + FORMAT, 7);
        for (i, rgb) in [inner, rim, rim, inner].into_iter().enumerate() {
            r.set_u32(packet.colour(i as u32), rgb);
        }
        vertices(packet, indices);
        r.set_u32(packet.0, depth as u32);
    }
}

fn arc(r: Records<'_>, angle: u16, radius: i16, width: i16) -> [[i16; 2]; 3] {
    let (x, z) = sincos(r, angle);
    core::array::from_fn(|i| {
        let size = i32::from(radius.wrapping_add((i as i16).wrapping_mul(width)));
        [x, z].map(|d| (((d >> 4) * size) >> 12) as i16)
    })
}

fn draw(r: Records<'_>, display: &impl Projection, ring: u32, pose: u32, radius: i16, flags: u16) {
    let mut view = camera(r, vector(r, pose + 36), Some(pose));
    if flags & SCREEN_ALIGNED != 0 {
        view.basis = basis(r, ring + POSE);
    }
    let divisions = i32::from(r.u16(ring + DIVISIONS) as i16) >> 3;
    let segments = if flags & HALF_ARC != 0 {
        divisions >> 1
    } else {
        divisions
    };
    if segments <= 0 {
        return;
    }
    let step = 512 / divisions;
    let octants = if flags & CONE != 0 { 2 } else { 8 };
    let width = r.u16(ring + BAND_WIDTH) as i16;
    let mut angle = 0;
    for i in 0..segments {
        let [a, b, c] = arc(r, angle, radius, width);
        angle = if i == divisions - 1 {
            512
        } else {
            angle + step as u16
        };
        let [d, e, f] = arc(r, angle, radius, width);
        for j in 0..octants {
            let flip = r.u32(FLIPS + 4 * j);
            let points = [a, b, e, d, c, f].map(|[mut x, mut z]| {
                if flip & 4 != 0 {
                    core::mem::swap(&mut x, &mut z);
                }
                if flip & 1 != 0 {
                    x = x.wrapping_neg();
                }
                if flip & 2 != 0 {
                    z = z.wrapping_neg();
                }
                project_local(&view, [i32::from(x), 0, i32::from(z)])
            });
            strip(r, display, ring, flags, segments, points);
        }
    }
}

fn visible(r: Records<'_>, display: &impl Projection, ring: u32, eye: Vec3) {
    let flags = r.u16(ring + OPTIONS);
    let policy = r.u16(ring + POLICY);
    let link = r.u32(ring + ATTACHMENT);
    let source = if link == 0 { 0 } else { r.u32(link + 52) };
    let sphere = flags & SPHERICAL != 0;
    let pose = pose::anchor(
        r,
        source,
        policy.into(),
        !sphere || policy & 4 != 0,
        link,
        ring + POSE,
    );
    let radius = r.u16(ring + WIDTH) as i16;
    if !in_range(vector(r, pose + 36), eye, i32::from(radius) << 4) {
        return;
    }
    if sphere {
        let colours = [r.u32(ring + COLOR), r.u32(ring + COLOR + 4)];
        dome::draw(r, display, r.u32(ring + DOME), pose, radius as u16, colours);
    } else {
        draw(r, display, ring, pose, radius, flags);
    }
}

pub fn rings(r: Records<'_>, display: &impl Projection, mut first: u32, eye: Vec3) {
    while first != 0 {
        if r.u8(first + FLAGS) & DEFER == 0 {
            visible(r, display, first, eye);
        }
        first = r.u32(first);
    }
}
