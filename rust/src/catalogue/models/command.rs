//! A model command has a four-byte header and eight index bytes. What
//! each index selects depends on both the shape and the shading mode.
use super::{COMMAND_BYTES, Error, LINKS, NORMALS, RADII, VERTICES};
use crate::records::Records;
#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Primitive {
    Triangle,
    Quad,
    Square,
    Rectangle,
    Strip,
    Fan,
}

impl Primitive {
    pub fn read(word: u32) -> Option<Self> {
        match (word >> 8) & 15 {
            3 => Some(Self::Triangle),
            4 => Some(Self::Quad),
            5 => Some(Self::Square),
            6 => Some(Self::Rectangle),
            7 => Some(Self::Strip),
            8 => Some(Self::Fan),
            _ => None,
        }
    }

    pub fn count(self) -> usize {
        match self {
            Self::Triangle => 3,
            Self::Quad => 4,
            Self::Strip => 2,
            _ => 1,
        }
    }
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Shade {
    FlatMono,
    FlatRgb,
    FaceMono,
    FaceRgb,
    VertexMono,
    VertexRgb,
    Special,
    Keep,
}

impl Shade {
    pub fn from_command(command: u8) -> Self {
        match (command >> 4) & 7 {
            0 => Self::FlatMono,
            1 => Self::FlatRgb,
            2 => Self::FaceMono,
            3 => Self::FaceRgb,
            4 => Self::VertexMono,
            5 => Self::VertexRgb,
            6 => Self::Special,
            _ => Self::Keep,
        }
    }

    pub fn rgb(self) -> bool {
        matches!(
            self,
            Self::FlatRgb | Self::FaceRgb | Self::VertexRgb | Self::Special
        )
    }

    pub fn lit(self) -> bool {
        matches!(
            self,
            Self::FaceMono | Self::FaceRgb | Self::VertexMono | Self::VertexRgb
        )
    }
}
/// Textured commands must start at a record whose sheet field was
/// relocated. The offset in a command is 16 bits, relative to LTD3.
/// Each entry is four-byte aligned within that chunk.
#[derive(Debug, PartialEq, Eq)]
pub(super) struct Materials {
    bytes: u32,
    textures: [u64; 256],
}

impl Materials {
    pub fn new(bytes: u32) -> Self {
        Self {
            bytes,
            textures: [0; 256],
        }
    }
    pub fn texture(&mut self, offset: u32) {
        if u16::try_from(offset).is_ok() {
            self.textures[(offset / 256) as usize] |= 1u64 << ((offset / 4) % 64);
        }
    }
    fn contains(&self, word: u32, shade: Shade) -> bool {
        let offset = word >> 16;
        if word & 0x80 == 0 {
            // Flat intensity reads byte 1. RGB reads a complete word.
            return shade == Shade::Keep || offset + if shade.rgb() { 4 } else { 2 } <= self.bytes;
        }
        offset.is_multiple_of(4)
            && self.textures[(offset / 256) as usize] & (1u64 << ((offset / 4) % 64)) != 0
    }
}

/// A few unlit rigid models carry a reflection despite having no
/// normals. Normal zero samples six bytes of the adjacent radii header.
/// Keep those bytes in place and never treat them as a lighting normal.
pub fn empty_basis(r: Records<'_>, normals: u32, radii: u32) -> bool {
    normals >= 12
        && normals.checked_add(16) == Some(radii)
        && r.u32(normals - 12) == u32::from_le_bytes(*b"LND4")
        && r.u32(normals - 8) == 16
        && r.u32(normals - 4) == 1
        && r.u32(normals) == 0
        && r.u32(radii - 12) == u32::from_le_bytes(*b"LRD3")
        && r.u32(radii - 8) == 16
        && r.u32(radii - 4) == 1
        && r.u32(radii) == 0
}

struct Limits {
    points: u32,
    radii: u32,
    normals: u32,
    reflections: u32,
}

impl Limits {
    /// A single command list addresses every geometry frame.
    fn for_frames(r: Records<'_>, model: u32, frames: u32, rigid: bool) -> Self {
        let mut limits = Self {
            points: u32::MAX,
            radii: u32::MAX,
            normals: u32::MAX,
            reflections: u32::MAX,
        };
        for frame in 0..frames {
            let [points, normals, radii] =
                [VERTICES, NORMALS, RADII].map(|field| r.u32(r.u32(model + field) + 4 + 4 * frame));
            let count = r.u32(normals);
            let reflected = if rigid && count == 0 && empty_basis(r, normals, radii) {
                1
            } else {
                count
            };
            limits.points = limits.points.min(r.u32(points));
            limits.radii = limits.radii.min(r.u32(radii));
            limits.normals = limits.normals.min(count);
            limits.reflections = limits.reflections.min(reflected);
        }
        limits
    }
    fn accepts(
        &self,
        r: Records<'_>,
        key: u32,
        word: u32,
        shape: Primitive,
        materials: &Materials,
    ) -> bool {
        let index = |i: u32| u32::from(r.u8(key + i));
        let within =
            |start: u32, count: u32, bound: u32| (0..count).all(|i| index(start + i) < bound);
        if !within(4, shape.count() as u32, self.points) {
            return false;
        }
        match shape {
            // A fan has inline colours and a wedge cap instead of a
            // material, even if its reflection bit happens to be set.
            Primitive::Fan => return index(8) < self.radii,
            Primitive::Rectangle | Primitive::Strip if !within(6, 2, self.radii) => return false,
            Primitive::Square if index(6) >= self.radii => return false,
            _ => {}
        }
        let shade = Shade::from_command(word as u8);
        if !materials.contains(word, shade) {
            return false;
        }
        let colours = match shade {
            Shade::VertexMono | Shade::VertexRgb => word & 7,
            Shade::FaceMono | Shade::FaceRgb => 1,
            _ => 0,
        };
        if colours > 4 || !within(8, colours, self.normals) {
            return false;
        }
        if word & 0x8000 != 0 {
            let corners = if word & 7 == 4 { 4 } else { 3 };
            let available = if shade == Shade::FlatMono {
                self.reflections
            } else {
                self.normals
            };
            if !within(4, corners, self.points) || !within(8, corners, available) {
                return false;
            }
        }
        true
    }
}

pub(super) fn check(
    r: Records<'_>,
    model: u32,
    frames: u32,
    rigid: bool,
    materials: &Materials,
) -> Result<(), Error> {
    let limits = Limits::for_frames(r, model, frames, rigid);
    let links = r.u32(model + LINKS);
    for i in 0..r.u32(links) {
        let key = links + 4 + COMMAND_BYTES * i;
        let word = r.u32(key);
        // Unknown shapes are skipped by the packet producer.
        if let Some(shape) = Primitive::read(word)
            && !limits.accepts(r, key, word, shape, materials)
        {
            return Err(Error::Commands);
        }
    }
    Ok(())
}
