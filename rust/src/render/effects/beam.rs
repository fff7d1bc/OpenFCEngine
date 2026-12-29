//! Bolts use four shaded faces. A strand decides at each joint whether
//! to emit two faces or a single clipped line. Rows without endpoints
//! have their own bounded, unlit stroke pass.
use super::{Light, Lighting, Projection, camera, in_range, trail, vector};
use crate::{
    camera::View,
    effects::{
        bolt,
        strand::{
            ATTACHED, COUNT, FLAGS, HEAD, HIDDEN, LIST, MOTION, PERIODIC, RETIRE, ROW_BYTES,
            ROW_RGB, ROWS, SEGMENTS, TAIL, endpoints::RADIUS,
        },
    },
    geometry::{Vec3, model_vector},
    records::Records,
    render::{
        line,
        packet::{BLEND, BYTES, COMMAND, CURSOR, FORMAT, Packet},
        projection::SPLIT,
        wide::{PilotView, pilot_view, selected_margin},
    },
};
use core::array::from_fn;

const EDGE: u32 = 0x4a2aac;
use crate::render::RENDERER;
const LIMIT: usize = 100;

fn near(r: Records<'_>, point: u32, parent: u32, eye: Vec3) -> bool {
    let origin = if parent == 0 {
        [0; 3]
    } else {
        vector(r, parent + 52)
    };
    let position = vector(r, point);
    in_range(from_fn(|i| position[i].wrapping_add(origin[i])), eye, 0)
}

fn midpoint(r: Records<'_>, key: u32) -> Vec3 {
    let a = vector(r, key);
    let b = vector(r, key + 12);
    from_fn(|i| ((i64::from(a[i]) + i64::from(b[i])) / 2) as i32)
}

fn visible(r: Records<'_>, display: &impl Lighting, packet: Packet, count: u32) -> bool {
    // Test illumination against the displayed arc. Its geometry and
    // the logical camera still use the original split projection.
    let mut margin = display.margin();
    if pilot_view(r) == PilotView::Selected {
        margin = selected_margin(margin);
    }
    // A thin line must also survive pixel rounding in both axes.
    super::super::projection::intersects(r, packet, count, margin)
        && (count != 2
            || [0, 2]
                .into_iter()
                .all(|i| r.u16(packet.xy(0) + i) >> 2 != r.u16(packet.xy(1) + i) >> 2))
}

fn tip(r: Records<'_>, display: &impl Projection, source: u32) -> Option<[i16; 3]> {
    let p = camera(r, vector(r, source), None).origin;
    let mut packed = p.map(|axis| (axis >> 4) as i16);
    (display.point(r, &mut packed) == 0xc0).then_some(packed)
}

struct Bolt {
    midpoint: [i32; 2],
    offset: [i32; 2],
    depth: i16,
    edge: u32,
    centre: u32,
}

impl Bolt {
    fn half(&self, r: Records<'_>, [x, y, _]: [i16; 3], sign: i32) {
        let (x, y) = (i32::from(x), i32::from(y));
        let [mx, my] = self.midpoint;
        let [dx, dy] = self.offset.map(|d| sign * d);
        let packet = Packet::allocate(r);
        packet.set_xy(r, 0, [x, y]);
        packet.set_xy(r, 1, [x + dx, y + dy]);
        packet.set_xy(r, 2, [mx + dx, my + dy]);
        packet.set_xy(r, 3, [mx, my]);
        for (i, c) in [self.edge, 0, 0, self.centre].into_iter().enumerate() {
            r.set_u32(packet.colour(i as u32), c);
        }
        r.set_u8(packet.0 + COMMAND, 0x5c);
        r.set_u8(packet.0 + FORMAT, 7);
        r.set_u8(packet.0 + BLEND, 2);
        r.set_u32(packet.0, self.depth as u32);
    }
}

fn draw_bolt(r: Records<'_>, display: &impl Lighting, key: u32, eye: Vec3) {
    if !near(r, key + 16, 0, eye) && !near(r, key + 28, 0, eye) {
        return;
    }
    let Some(a) = tip(r, display, key + 16) else {
        return;
    };
    let Some(b) = tip(r, display, key + 28) else {
        return;
    };
    let [x, y, z] = a.map(i32::from);
    let [tx, ty, tz] = b.map(i32::from);
    let half = i32::from(r.u16(key + 68) as i16) >> 1;
    let width = trail::ratio(half << 10, z).max(3);
    let [dy, dx] = trail::offset(x - tx, ty - y, width);
    let bolt = Bolt {
        midpoint: [(x + tx) >> 1, (y + ty) >> 1],
        offset: [dx, dy],
        depth: (((z + tz) >> 1) - 200) as i16,
        edge: r.u32(EDGE) & 0xffffff00,
        centre: r.u32(key + 64),
    };
    let first = r.u32(CURSOR);
    for end in [a, b] {
        bolt.half(r, end, 1);
        bolt.half(r, end, -1);
    }
    if (0..4).any(|i| visible(r, display, Packet(first + i * BYTES), 4)) {
        display.emit(Light::Laser, midpoint(r, key + 16), 0, bolt.centre);
    }
}

pub fn bolts(r: Records<'_>, display: &impl Lighting, eye: Vec3) {
    let mut key = r.u32(bolt::POOL.0 + 4);
    while key != 0 {
        draw_bolt(r, display, key, eye);
        key = r.u32(key);
    }
}

fn widths(r: Records<'_>, strand: u32, count: u32) {
    let radius = |field| i32::from(r.u16(r.u32(strand + field) + RADIUS) as i16) << 4;
    let mut current = radius(HEAD);
    let step = trail::ratio(radius(TAIL) - current, count as i32);
    for i in 0..count {
        let previous = i.saturating_sub(1);
        // Even a zero-length strand samples slot 1 at the first joint.
        let next = if i == 0 { 1 } else { (i + 1).min(count - 1) };
        let mask = trail::mask(r, i) | trail::mask(r, previous) | trail::mask(r, next);
        if mask & 1 == 0 {
            trail::joint(r, i, previous, next, current);
        }
        current = (current + step).max(0);
    }
}

fn light(
    r: Records<'_>,
    display: &impl Lighting,
    strand: u32,
    start: u32,
    packet: Packet,
    vertices: u32,
) {
    let flags = r.u16(strand + FLAGS);
    if flags & (RETIRE | PERIODIC | ATTACHED) != RETIRE || r.u16(strand + MOTION) == 0 {
        return;
    }
    let head = r.u32(strand + HEAD);
    let tail = r.u32(strand + TAIL);
    if head != 0
        && tail != 0
        && (r.u32(head) != 0) == (r.u32(tail) != 0)
        && visible(r, display, packet, vertices)
    {
        display.emit(
            Light::Electric,
            midpoint(r, start),
            0,
            r.u32(packet.colour(0)),
        );
    }
}

fn clip(r: Records<'_>, a: &mut [i16; 2], b: &mut [i16; 2]) -> bool {
    // Software advances one unit toward the second end. Ties use Y,
    // including coincident points. Narrow both differences first.
    if r.u32(RENDERER) as i32 <= 0 {
        let delta = [b[0].wrapping_sub(a[0]), b[1].wrapping_sub(a[1])];
        let axis = usize::from(delta[0].unsigned_abs() <= delta[1].unsigned_abs());
        a[axis] = a[axis].wrapping_add(if delta[axis] < 0 { -1 } else { 1 });
    }
    line::clip(a, b, r.u8(SPLIT) != 0)
}

fn thin(r: Records<'_>, display: &impl Lighting, strand: u32, row: u32, i: u32, depth: u32) {
    let point = trail::point(i);
    let xy = |p| [r.u16(p) as i16, r.u16(p + 2) as i16];
    let mut a = xy(point);
    let mut b = xy(point + 8);
    let accepted = clip(r, &mut a, &mut b);
    // The projected first endpoint changes even if the line was rejected.
    r.set_u16(point, a[0] as u16);
    r.set_u16(point + 2, a[1] as u16);
    if !accepted {
        return;
    }
    let packet = Packet::allocate(r);
    r.set_u32(packet.0, depth);
    r.set_u8(packet.0 + COMMAND, 0x32);
    r.set_u8(packet.0 + BLEND, 2);
    packet.set_xy(r, 0, a.map(i32::from));
    packet.set_xy(r, 1, b.map(i32::from));
    r.set_u8(packet.colour(0), 0);
    trail::colour(r, packet, 0, Some(row + ROW_RGB));
    light(r, display, strand, r.u32(row) + 12 * i, packet, 2);
}

fn thick(
    r: Records<'_>,
    display: &impl Lighting,
    strand: u32,
    row: u32,
    i: u32,
    depth: u32,
    positive: bool,
) {
    let corners = if positive {
        [(0, 0), (1, 0), (1, 1), (0, 1)]
    } else {
        [(0, 0), (0, -1), (1, -1), (1, 0)]
    };
    let Some(packet) = trail::vertices(r, i, corners) else {
        return;
    };
    r.set_u8(packet.0 + COMMAND, 0x5c);
    r.set_u8(packet.0 + BLEND, 2);
    r.set_u8(packet.colour(0), 0);
    for j in 0..4 {
        let lit = j == 0 || j == if positive { 1 } else { 3 };
        trail::colour(r, packet, j, lit.then_some(row + ROW_RGB));
    }
    r.set_u32(packet.0, depth);
    light(r, display, strand, r.u32(row) + 12 * i, packet, 4);
}

fn draw_row(r: Records<'_>, display: &impl Lighting, strand: u32, row: u32, eye: Vec3) {
    let segments = r.u16(row + SEGMENTS) as i16;
    if segments < 0 {
        return;
    }
    let source = r.u32(row);
    let local = r.u8(strand + FLAGS) & ATTACHED as u8 != 0;
    let parent = if local {
        r.u32(r.u32(strand + HEAD))
    } else {
        0
    };
    let segments = segments as u32;
    if !near(r, source, parent, eye) && !near(r, source + 12 * segments, parent, eye) {
        return;
    }
    for i in 0..=segments {
        trail::pack(r, i, local, |axis| r.u32(source + 12 * i + 4 * axis) as i32);
    }
    trail::project(r, display, local.then_some(parent + 4), segments + 1);
    widths(r, strand, segments + 1);
    for i in 0..segments {
        if (trail::mask(r, i) | trail::mask(r, i + 1)) & 1 != 0 {
            continue;
        }
        let depth = trail::midpoint(r, i);
        if trail::thick(r, i) {
            thick(r, display, strand, row, i, depth, false);
            thick(r, display, strand, row, i, depth, true);
        } else {
            thin(r, display, strand, row, i, depth);
        }
    }
}

fn batch(r: Records<'_>, display: &impl Projection, row: u32, source: u32, segments: usize) {
    let mut points = [[0i16; 3]; LIMIT];
    let mut masks = [0; LIMIT];
    let basis = View::rotation(r);
    for (i, p) in points[..=segments].iter_mut().enumerate() {
        let position = vector(r, source + 12 * i as u32);
        let packed = from_fn(|j| {
            let delta = position[j].wrapping_sub(View::eye_component(r, j as u32) as i32);
            i32::from((delta >> 4) as i16)
        });
        *p = model_vector(&basis, packed).map(|d| d as i16);
    }
    display.points(r, &mut points[..=segments], &mut masks[..=segments]);
    for i in 0..segments {
        if (masks[i] | masks[i + 1]) & 1 != 0 {
            continue;
        }
        let [x, y, z] = points[i];
        let [tx, ty, _] = points[i + 1];
        let mut a = [x, y];
        let mut b = [tx, ty];
        if !clip(r, &mut a, &mut b) {
            continue;
        }
        let packet = Packet::allocate(r);
        r.set_u32(packet.0, z as u32);
        r.set_u8(packet.0 + COMMAND, 0x32);
        r.set_u8(packet.0 + BLEND, 2);
        packet.set_xy(r, 0, a.map(i32::from));
        packet.set_xy(r, 1, b.map(i32::from));
        r.set_u32(packet.colour(0), r.u32(row + ROW_RGB) << 8);
    }
}

fn stroke(r: Records<'_>, display: &impl Projection, row: u32, eye: Vec3) {
    let segments = r.u16(row + SEGMENTS) as i16;
    if segments < 0 {
        return;
    }
    let mut source = r.u32(row);
    let mut segments = segments as usize;
    if !near(r, source, 0, eye) && !near(r, source + 12 * segments as u32, 0, eye) {
        return;
    }
    // Batches share the last endpoint of the preceding batch.
    while segments >= LIMIT {
        batch(r, display, row, source, LIMIT - 1);
        source += 12 * (LIMIT as u32 - 1);
        segments -= LIMIT - 1;
    }
    batch(r, display, row, source, segments);
}

pub fn strokes(r: Records<'_>, display: &impl Projection, strand: u32, eye: Vec3) {
    if r.u16(strand + FLAGS) & HIDDEN != 0 {
        return;
    }
    let rows = r.u16(strand + COUNT) as i16;
    if rows <= 0 {
        return;
    }
    let mut row = r.u32(strand + ROWS);
    for _ in 0..rows {
        stroke(r, display, row, eye);
        row += ROW_BYTES;
    }
}

pub fn strands(r: Records<'_>, display: &impl Lighting, eye: Vec3) {
    let mut strand = r.u32(LIST);
    while strand != 0 {
        if r.u32(strand + HEAD) == 0 && r.u32(strand + TAIL) == 0 {
            strokes(r, display, strand, eye);
        } else if r.u16(strand + FLAGS) & HIDDEN == 0 {
            let count = r.u16(strand + COUNT) as i16;
            for i in 0..count {
                draw_row(
                    r,
                    display,
                    strand,
                    r.u32(strand + ROWS) + i as u32 * ROW_BYTES,
                    eye,
                );
            }
        }
        strand = r.u32(strand);
    }
}
