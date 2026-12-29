//! The environment map uses the original model vertices. The projected
//! corners are shared with the following ordinary surface packet.
use crate::{
    camera::VIEW,
    catalogue::models::FEATURES,
    contacts::{BASIS, ORIGIN, Shape, basis, packed, vector},
    geometry::{Vec3, inverse_root, model_vector, rotate, transpose},
    records::Records,
    render::{
        material::{self, RGB_PALETTE},
        model::VERTEX_BASE,
        packet::{self, Packet},
    },
    terrain::level::SHEETS,
};
use core::array::from_fn;

pub(crate) const REFLECTION: u32 = 0x4a05b8;
const IMAGE: u32 = SHEETS + 9 * 4;

pub(super) struct View {
    pose: u32,
    points: u32,
    normals: u32,
    eye: Vec3,
}

impl View {
    pub fn new(r: Records<'_>, shape: Shape, model: u32, normals: u32, flags: u8) -> Self {
        let pose = shape.key() + BASIS;
        let mut view = Self {
            pose,
            points: 0,
            normals,
            eye: [0; 3],
        };
        if flags & 0x40 != 0 {
            view.points = r.u32(VERTEX_BASE);
            let camera = vector(r, r.u32(VIEW));
            let origin = vector(r, shape.key() + ORIGIN);
            let offset = from_fn(|i| camera[i].wrapping_sub(origin[i]));
            view.eye = rotate(&transpose(&basis(r, pose)), offset).map(|v| v >> 2);
            r.set_u8(REFLECTION, ((r.u32(model + FEATURES) >> 26) & 8) as u8);
        }
        view
    }

    fn coordinates(&self, r: Records<'_>, command: u32, packet: Packet, i: u32) {
        let point = packed(r, self.points + 8 * u32::from(r.u8(command + 4 + i)));
        // A flat reflection can use index zero immediately beyond an
        // empty normal block. Some models use the next header as the
        // basis, so the address matters even when there are no normals.
        let normal = packed(r, self.normals + 8 * u32::from(r.u8(command + 8 + i)));
        let incident = from_fn(|axis| {
            let delta = self.eye[axis].wrapping_sub(point[axis] << 4);
            i32::from((delta >> 4) as i16)
        });
        let mirrored = reflect(incident, normal);
        let direction = model_vector(&basis(r, self.pose), mirrored);
        let [u, v] = atlas(r, direction);
        r.set_u8(packet.uv(i), u);
        r.set_u8(packet.uv(i) + 1, v);
    }

    pub fn overlay(&self, r: Records<'_>, command: u32, packet: Packet) -> Packet {
        let surface = Packet::allocate(r);
        r.set_u8(
            surface.0 + packet::COMMAND,
            r.u8(packet.0 + packet::COMMAND),
        );
        r.set_u32(surface.0, r.u32(packet.0));
        for i in 0..4 {
            r.set_u32(surface.xy(i), r.u32(packet.xy(i)));
        }

        let quad = r.u8(command) & 7 == 4;
        for i in 0..3 {
            self.coordinates(r, command, packet, i);
        }
        for i in 0..3 {
            r.set_u8(packet.colour(i), 128);
        }
        if quad {
            self.coordinates(r, command, packet, 3);
            r.set_u8(packet.colour(3), 128);
        }
        r.set_u8(
            packet.0 + packet::COMMAND,
            r.u8(REFLECTION) | if quad { 0x84 } else { 0x83 },
        );
        let image = r.u32(IMAGE);
        r.set_u32(
            packet.0 + packet::PALETTE,
            r.u32(image + 48).wrapping_add(RGB_PALETTE),
        );
        material::image(r, packet, image);
        surface
    }
}

fn reflect(incident: Vec3, normal: Vec3) -> Vec3 {
    let dot = incident
        .into_iter()
        .zip(normal)
        .fold(0i32, |sum, (a, b)| sum.wrapping_add(a.wrapping_mul(b)));
    let projection = dot >> 12;
    from_fn(|i| (normal[i].wrapping_mul(projection) >> 11).wrapping_sub(incident[i]))
}

fn atlas(r: Records<'_>, [x, y, z]: Vec3) -> [u8; 2] {
    let norm = (x * x).wrapping_add(y * y).wrapping_add(z * z) >> 12;
    let scale = if norm > 0 {
        inverse_root(r, norm << 4) >> 4
    } else {
        0
    };
    let coordinate = |axis: i32, offset: u8| {
        let value = 4096 + (axis.wrapping_mul(scale) >> 12);
        ((value.clamp(0, 8063) >> 6) as u8) + offset
    };
    [coordinate(x, 1), coordinate(z, 125)]
}
