//! A dome reflects its generating arc in patch order before projecting
//! the shared mesh. The colour ramp advances once per band of faces.
use super::{Projection, camera, project_local, vector};
use crate::{
    contacts::packed,
    effects::dome::{COLUMNS, COUNT, FACES, FLAGS, HALF_STEPS, MASKS, POINTS, ROWS, VERTICES},
    records::Records,
    render::packet::{BLEND, COMMAND, FORMAT, Packet},
    weapons::area::pulse,
};

const POSITIVE_Y: u8 = 2;
const FORWARD: u8 = 4;
const USE_BASIS: u8 = 8;

struct Patch {
    axes: [u32; 3],
    scale: [i16; 3],
}

fn patches(radius: u16, mode: u8, mut visit: impl FnMut(Patch)) {
    let scale = |flip: bool| (if flip { radius.wrapping_neg() } else { radius }) as i16;
    for y in [false, true] {
        if y && mode & POSITIVE_Y != 0 {
            continue;
        }
        for z in [false, true] {
            if z && mode & FORWARD != 0 {
                continue;
            }
            for i in 0..4 {
                let (x, swap) = if z { (i & 1, i >> 1) } else { (i >> 1, i & 1) };
                visit(Patch {
                    axes: if swap == 0 { [0, 1, 2] } else { [2, 1, 0] },
                    scale: [scale(x != 0), scale(y), scale(z)],
                });
            }
        }
    }
}

impl Patch {
    fn write(&self, r: Records<'_>, points: u32, source: u32, count: u32) {
        for i in 0..count {
            for j in 0..3 {
                let value = r.u16(source + 8 * i + 2 * self.axes[j]) as i16;
                let scaled = (i32::from(value) * i32::from(self.scale[j])) >> 12;
                r.set_u16(points + 8 * i + 2 * j as u32, scaled as u16);
            }
        }
    }
}

struct Ramp {
    value: [u16; 3],
    step: [u16; 3],
}

impl Ramp {
    fn new(start: u32, end: u32, columns: u8) -> Self {
        let lanes =
            |rgb: u32| core::array::from_fn::<_, 3, _>(|i| ((rgb >> (8 * i)) & 255) as u16 * 16);
        let value = lanes(start);
        let end = lanes(end);
        let steps = match columns as i8 {
            0 => 1,
            n => i32::from(n),
        };
        let step =
            core::array::from_fn(|i| ((i32::from(end[i]) - i32::from(value[i])) / steps) as u16);
        Self { value, step }
    }

    fn colour(&self) -> u32 {
        self.value.iter().enumerate().fold(0, |rgb, (i, &v)| {
            rgb | (u32::from((v >> 4) as u8) << (8 + 8 * i))
        })
    }

    fn next(&mut self) -> [u32; 2] {
        let from = self.colour();
        for (value, step) in self.value.iter_mut().zip(self.step) {
            *value = value.wrapping_add(step);
        }
        [from, self.colour()]
    }
}

fn face(r: Records<'_>, key: u32, points: u32, masks: u32, [from, to]: [u32; 2]) {
    let corners = if r.u8(key) == 4 { 4 } else { 3 };
    let mut vertices = [0; 4];
    let mut clip = 0;
    for (i, p) in vertices.iter_mut().take(corners).enumerate() {
        let index = i32::from(r.u8(key + 1 + i as u32) as i8);
        *p = points.wrapping_add_signed(8 * index);
        clip |= r.u8(masks.wrapping_add_signed(index));
    }
    if clip != 0xc0 {
        return;
    }
    let depth = vertices[..corners]
        .iter()
        .map(|&p| r.u16(p + 4) as i16)
        .min()
        .unwrap();
    let packet = Packet::allocate(r);
    r.set_u8(packet.0 + COMMAND, 0x58 + corners as u8);
    r.set_u8(packet.0 + BLEND, 2);
    if corners == 4 {
        r.set_u32(packet.colour(3), from);
    }
    r.set_u32(packet.colour(0), from);
    r.set_u32(packet.colour(2), to);
    r.set_u32(packet.colour(1), to);
    // Projection and packet storage can overlap. Transfer the fourth
    // vertex first and read Y only after writing the matching X.
    let transfer = |i: usize| {
        let dest = packet.xy(i as u32);
        r.set_u16(dest, r.u16(vertices[i]));
        let y = r.u16(vertices[i] + 2);
        if i == 2 {
            r.set_u8(packet.0 + FORMAT, 7);
        }
        r.set_u16(dest + 2, y);
    };
    if corners == 4 {
        transfer(3);
    }
    for i in 0..3 {
        transfer(i);
    }
    r.set_u32(packet.0, (i32::from(depth) - 256) as u32);
}

pub(super) fn draw(
    r: Records<'_>,
    display: &impl Projection,
    dome: u32,
    pose: u32,
    radius: u16,
    colours: [u32; 2],
) {
    let mode = r.u8(dome + FLAGS);
    let vertices = r.u16(dome + VERTICES) as i16;
    if vertices <= 0 {
        return;
    }
    let vertices = vertices as u32;
    let source = r.u32(dome);
    let points = r.u32(dome + POINTS);
    let masks = r.u32(dome + MASKS);
    let view = camera(
        r,
        vector(r, pose + 36),
        (mode & USE_BASIS != 0).then_some(pose),
    );
    let mut count = 0;
    patches(radius, mode, |patch| {
        patch.write(r, points + 8 * count, source, vertices);
        count += vertices;
    });
    for i in 0..count {
        let key = points + 8 * i;
        let transformed = project_local(&view, packed(r, key));
        for (j, axis) in transformed.into_iter().enumerate() {
            r.set_u16(key + 2 * j as u32, axis as u16);
        }
    }
    display.mesh(r, points, masks, count);
    let rows = r.u8(dome + ROWS);
    let columns = r.u8(dome + COLUMNS);
    let mut ramp = Ramp::new(colours[0], colours[1], columns);
    // Only the first visible band consumes the first gradient step.
    let mut remaining = if mode & HALF_STEPS != 0 {
        rows.wrapping_mul(columns)
    } else {
        0
    };
    let mut band = None;
    let first = r.u32(dome + FACES);
    let faces = r.u16(dome + COUNT) as i16;
    for i in 0..faces {
        remaining = remaining.wrapping_sub(1);
        if (remaining as i8) < 0 {
            remaining = rows.wrapping_sub(1);
            band = Some(ramp.next());
        }
        if let Some(colours) = band {
            for j in (0..count).step_by(vertices as usize) {
                face(r, first + 5 * i as u32, points + 8 * j, masks + j, colours);
            }
        }
    }
}

pub fn pulses(r: Records<'_>, display: &impl Projection) {
    pulse::visible(r, |dome, pose, radius, colour| {
        draw(r, display, dome, pose, radius, [0, colour])
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{records::fixture, render::packet::CURSOR};

    #[test]
    fn overlapping_face_reads_the_fourth_vertex_before_the_first_x_overwrites_y() {
        fixture(0x490000, 0x90000, |r| {
            let start = 0x491000;
            let face_key = 0x490200;
            let masks = 0x490400;
            r.set_u32(CURSOR, start);
            let xy = Packet(start).xy(0);
            let points = xy - 2;
            r.set_u8(face_key, 4);
            // All four corners alias the first point. Colour 3 replaces
            // X, then vertex 0 writes the replacement over its own Y.
            r.set_u16(points, 100);
            r.set_u16(points + 2, 23);
            r.set_u16(points + 4, 400);
            r.set_u8(masks, 0xc0);
            face(r, face_key, points, masks, [17 << 16, 0]);
            assert_eq!(r.u16(xy + 14), 23);
            assert_eq!((r.u16(xy), r.u16(xy + 2)), (17, 17));
            assert_eq!(r.u32(start), 144);
        });
    }

    #[test]
    fn reflected_patch_order_and_signed_gradient() {
        let mut order = Vec::new();
        patches(512, POSITIVE_Y, |p| order.push((p.axes[0], p.scale)));
        assert_eq!(
            order,
            [
                (0, [512, 512, 512]),
                (2, [512, 512, 512]),
                (0, [-512, 512, 512]),
                (2, [-512, 512, 512]),
                (0, [512, 512, -512]),
                (0, [-512, 512, -512]),
                (2, [512, 512, -512]),
                (2, [-512, 512, -512]),
            ]
        );
        let mut ramp = Ramp::new(0x400080, 0x000840, 2);
        assert_eq!(ramp.next(), [0x40008000, 0x20046000]);
        assert_eq!(ramp.next(), [0x20046000, 0x00084000]);
    }
}
