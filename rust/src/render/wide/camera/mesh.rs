//! Only a second projection needs these stricter conditions. A rejected
//! model still draws in the original camera and reports its visibility.
use super::{BASE, MAX_PACKETS, Validation, WORLD_END};
use crate::{
    camera::VIEW,
    catalogue::models::{
        self,
        command::{Primitive, Shade, empty_basis},
    },
    contacts::{DRAW_FLAGS, Shape},
    geometry::Joint,
    records::Records,
    terrain::level::SHEETS,
};
use core::ops::Range;

pub const INSTANCE_BYTES: u32 = 80;
const HEADER: u32 = models::BOXES + 4;
const MAX_JOINTS: u32 = 32;

#[derive(Clone, Copy, PartialEq, Eq)]
pub struct Mesh {
    pub vertices: u32,
    pub capacity: u32,
    pub articulated: bool,
    pub reflected: bool,
    pub effects: bool,
}
impl Mesh {
    pub fn plain(self) -> bool {
        !self.articulated && !self.reflected && !self.effects
    }
}

struct Coverage {
    seen: [bool; 256],
    total: u32,
    limit: u32,
}
impl Coverage {
    fn new(limit: u32) -> Self {
        Self {
            seen: [false; 256],
            total: 0,
            limit,
        }
    }
    fn write(&mut self, range: Range<u32>) -> Option<()> {
        if range.end > self.limit {
            return None;
        }
        for index in range {
            if core::mem::replace(&mut self.seen[index as usize], true) {
                return None;
            }
            self.total += 1;
        }
        Some(())
    }
}

impl Validation {
    /// Hierarchy and channel pointers name the payload, twelve bytes
    /// after the tag. The initial loader has already installed them.
    fn payload(&self, r: Records<'_>, data: u32, tag: [u8; 4], limit: u32) -> Option<u32> {
        let header = data.checked_sub(12)?;
        if !self.valid(r, header, 12) || r.u32(header) != u32::from_le_bytes(tag) {
            return None;
        }
        let size = r.u32(header + 4).checked_sub(12)?;
        (size <= limit && self.valid(r, data, size)).then_some(size)
    }

    fn hierarchy(
        &self,
        r: Records<'_>,
        model: u32,
        frame: u32,
        vertices: u32,
        normals: u32,
    ) -> Option<()> {
        let parts = r.u32(model + models::HIERARCHY);
        let channels = r.u32(model + models::POSES);
        let bytes = self.payload(r, parts, *b"YHD3", MAX_JOINTS * Joint::BYTES)?;
        let samples = self.payload(r, channels, *b"IMD3", 2 * (65536 + 4096))? / 2;
        if !bytes.is_multiple_of(Joint::BYTES) || samples == 0 {
            return None;
        }
        let mut points = Coverage::new(vertices);
        let mut dirs = Coverage::new(normals);
        let mut depth = 0;
        // A row derives its matrix from the preceding slot. Require
        // every vertex and normal exactly once, including the last row,
        // so the wider view cannot reuse an earlier model's scratch.
        for i in 0..bytes / Joint::BYTES {
            let part = Joint(parts + i * Joint::BYTES);
            let d = part.slot(r);
            if d == 0
                || d >= models::MATRIX_CAPACITY
                || d > depth + 1
                || part.last(r) != (i + 1 == bytes / Joint::BYTES)
            {
                return None;
            }
            depth = d;
            dirs.write(part.normals(r))?;
            points.write(part.points(r))?;
            for axis in 0..6 {
                if part.indexed(r, axis) && u32::from(part.field(r, axis)) + frame >= samples {
                    return None;
                }
            }
        }
        (points.total == vertices && dirs.total == normals).then_some(())
    }

    fn frame(&self, r: Records<'_>, key: u32, frame: u32) -> Option<u32> {
        let table = r.u32(key);
        let slot = 4 + 4 * frame;
        if !self.valid(r, table, slot + 4) || frame >= r.u32(table) {
            return None;
        }
        Some(r.u32(table + slot))
    }
    fn count(&self, r: Records<'_>, key: u32, stride: u32) -> Option<u32> {
        if !self.valid(r, key, 4) {
            return None;
        }
        let count = r.u32(key);
        (count <= models::POINT_CAPACITY && self.valid(r, key, 4 + stride * count)).then_some(count)
    }

    pub fn mesh(&self, r: Records<'_>, shape: Shape, flags: u32, used: u32) -> Option<Mesh> {
        if !self.valid(r, shape.key(), INSTANCE_BYTES) || flags & 32 != 0 {
            return None;
        }
        let model = r.u32(shape.key());
        if !self.valid(r, model, HEADER) {
            return None;
        }
        let current = shape.frame(r) as u32;
        let features = r.u32(model + models::FEATURES);
        if current > 4095 || current >= features & 65535 {
            return None;
        }
        let articulated = features & models::ARTICULATED != 0;
        let frame = if articulated { 0 } else { current };
        let points = self.frame(r, model + models::VERTICES, frame)?;
        let normals = self.frame(r, model + models::NORMALS, frame)?;
        let nv = self.count(r, points, 8)?;
        let nn = self.count(r, normals, 8)?;
        if nv == 0 {
            return None;
        }
        if articulated {
            self.hierarchy(r, model, current, nv, nn)?;
        }
        let commands = r.u32(model + models::LINKS);
        let materials = r.u32(model + models::MATERIALS);
        let radii = self.frame(r, model + models::RADII, frame)?;
        if !self.valid(r, commands, 4)
            || !self.valid(r, r.u32(model + models::BOXES), 16 + 16 * frame)
        {
            return None;
        }
        let count = r.u32(commands);
        let room = MAX_PACKETS.checked_sub(used)?;
        if count == 0
            || count > 2048
            || count > room
            || !self.valid(r, commands, 4 + models::COMMAND_BYTES * count)
        {
            return None;
        }
        let empty = !articulated
            && nn == 0
            && normals >= 12
            && self.valid(r, normals - 12, 32)
            && empty_basis(r, normals, radii);
        let mut info = Mesh {
            vertices: nv,
            capacity: count,
            articulated,
            effects: false,
            reflected: false,
        };
        // Reserve the entire mesh before touching the private arena,
        // including hidden faces, reflection layers and every fan wedge.
        for i in 0..count {
            let p = commands + 4 + models::COMMAND_BYTES * i;
            let word = r.u32(p);
            let primitive = Primitive::read(word)?;
            let shade = Shade::from_command(word as u8);
            let reflected = word & 0x8000 != 0;
            let index = |offset| u32::from(r.u8(p + offset));
            let offset = word >> 16;
            let corners = match primitive {
                Primitive::Triangle => 3,
                Primitive::Quad => 4,
                Primitive::Rectangle => return None,
                Primitive::Fan | Primitive::Strip | Primitive::Square => {
                    info.effects = true;
                    let nr = self.count(r, radii, 2)?;
                    if index(4) >= nv {
                        return None;
                    }
                    if primitive == Primitive::Fan {
                        // A fan has inline colours, even when flagged for reflection.
                        if !matches!(offset, 4 | 8 | 12) || index(8) >= nr {
                            return None;
                        }
                        info.capacity += offset - 1;
                        if info.capacity > room {
                            return None;
                        }
                        continue;
                    }
                    if reflected
                        || !matches!(shade, Shade::FlatMono | Shade::Special)
                        || index(6) >= nr
                        || (primitive == Primitive::Strip && (index(5) >= nv || index(7) >= nr))
                    {
                        return None;
                    }
                    4
                }
            };
            if (0..primitive.count() as u32).any(|j| index(4 + j) >= nv) {
                return None;
            }
            let textured = word & 128 != 0;
            if word & 7 != corners
                || shade == Shade::Keep
                || !self.valid(r, materials, offset + if textured { 16 } else { 4 })
                || (textured && !self.valid(r, r.u32(materials + offset + 12), 52))
            {
                return None;
            }
            let required = if reflected {
                info.reflected = true;
                info.capacity += 1;
                if info.capacity > room {
                    return None;
                }
                corners
            } else {
                match shade {
                    Shade::FaceMono | Shade::FaceRgb => 1,
                    Shade::VertexMono | Shade::VertexRgb => primitive.count() as u32,
                    _ => 0,
                }
            };
            let available = if empty && reflected && shade == Shade::FlatMono {
                1
            } else {
                nn
            };
            if (0..required).any(|j| index(8 + j) >= available) {
                return None;
            }
        }
        // A rigged reflection uses the frame-zero vertices and the posed
        // normals. hierarchy() checked full coverage of both arrays, and
        // the parts pass restores the normal scratch after projection.
        if info.reflected
            && (r.u8(shape.key() + DRAW_FLAGS) & 0x40 == 0
                || !self.valid(r, r.u32(VIEW), 12)
                || !self.valid(r, r.u32(SHEETS + 9 * 4), 52))
        {
            return None;
        }
        Some(info)
    }
}

/// A live model often occupies memory independent of both the world
/// globals and the drawing scratch. Overlap needs the complete snapshot
/// because a command or part could change after it passed validation.
pub fn stable(r: Records<'_>, shape: Shape, mesh: Mesh, projected: bool) -> bool {
    let separate = |key: u32, bytes: u32| (WORLD_END..BASE).contains(&key) && bytes <= BASE - key;
    let model = r.u32(shape.key());
    if !separate(shape.key(), INSTANCE_BYTES) || !separate(model, HEADER) {
        return false;
    }
    let links = r.u32(model + models::LINKS);
    if !separate(links, 4 + models::COMMAND_BYTES * r.u32(links)) {
        return false;
    }
    if projected {
        return true;
    }
    let frame = if mesh.articulated {
        0
    } else {
        shape.frame(r) as u32
    };
    let slot = 4 + 4 * frame;
    let points = r.u32(model + models::VERTICES);
    let normals = r.u32(model + models::NORMALS);
    separate(points, slot + 4)
        && separate(normals, slot + 4)
        && separate(r.u32(points + slot), 4 + mesh.vertices * 8)
        && (!mesh.articulated
            || separate(r.u32(model + models::HIERARCHY), MAX_JOINTS * Joint::BYTES))
}
