//! Cobj models remain in the mission allocation. Tagged chunks select
//! the header, geometry and material tables. Replace file offsets in
//! place and publish the finished model only after every binding succeeds.
use super::{
    chunks::{Chunks, HEADER, Span},
    descriptors, materials,
};
use crate::{
    geometry::Joint,
    records::Records,
    terrain::level::{POINTS, SHEETS},
};
use core::ops::Range;

pub mod command;
mod geometry;
pub use geometry::{BANK_BYTES, BANKS};
#[cfg(test)]
mod tests;

const CHANNELS: u32 = 8;
pub const FEATURES: u32 = 12;
const CLIPS: u32 = 16;
pub const HIERARCHY: u32 = 20;
pub const POSES: u32 = 24;
pub const VERTICES: u32 = 28;
pub const NORMALS: u32 = 32;
pub const LINKS: u32 = 36;
pub const MATERIALS: u32 = 40;
pub const RADII: u32 = 44;
pub(crate) const BOXES: u32 = 52;
const SHADE: u32 = 56;
const HAS_CHANNELS: u32 = 0x01000000;
pub const ARTICULATED: u32 = 0x02000000;
pub const COMMAND_BYTES: u32 = 12;
const CLIP_BYTES: u32 = 16;
pub const POINT_CAPACITY: u32 = 256;
pub const MATRIX_CAPACITY: u32 = 8;

#[derive(Debug, PartialEq, Eq)]
pub enum Error {
    Data,
    Header,
    Length,
    Bank,
    References,
    Geometry,
    Storage,
    Model,
    Boxes,
    Channels,
    Required,
    Articulated,
    Table,
    Material,
    Sheet,
    Palette,
    Commands,
}

#[derive(Default)]
struct Parts {
    model: Option<u32>,
    boxes: Option<Span>,
    shade: u32,
    clips: u32,
    hierarchy: Option<Range<u32>>,
    poses: Option<Range<u32>>,
    links: Option<Range<u32>>,
    materials: Option<Range<u32>>,
    channels: Option<Span>,
    palette: Option<Span>,
}

impl Parts {
    fn read(r: Records<'_>, item: u32, tables: &mut geometry::Tables) -> Result<Self, Error> {
        let (base, bytes) = descriptors::data(r, item, HEADER).ok_or(Error::Data)?;
        let mut chunks = Chunks::new(r, base, bytes).map_err(|_| Error::Data)?;
        let mut parts = Self::default();
        while chunks.remaining() != 0 {
            if chunks.remaining() < HEADER {
                return Err(Error::Header);
            }
            let chunk = chunks
                .next_span()
                .map_err(|_| Error::Length)?
                .ok_or(Error::Header)?;
            let key = chunk.key;
            let bytes = chunk.span.checked_sub(HEADER).ok_or(Error::Length)?;
            let body = key + HEADER..key + chunk.span;
            match &chunk.tag.to_le_bytes() {
                b"IGD4" => {
                    if chunk.span < SHADE + 4 {
                        return Err(Error::Model);
                    }
                    parts.model = Some(key);
                }
                b"BBD3" => {
                    if chunk.span < 16 {
                        return Err(Error::Boxes);
                    }
                    parts.boxes = Some(chunk);
                }
                b"SHD3" => parts.shade = key + 8,
                b"DmnA" => {
                    r.set_u32(key + 8, bytes / CLIP_BYTES);
                    parts.clips = key + 8;
                }
                b"YHD3" => parts.hierarchy = Some(body),
                b"IMD3" => parts.poses = Some(body),
                b"LQD3" => parts.links = Some(body),
                b"LTD3" => parts.materials = Some(body),
                b"ATD3" => parts.channels = Some(chunk),
                b"LAD3" => parts.palette = Some(chunk),
                _ => tables.remember(r, chunk)?,
            }
        }
        Ok(parts)
    }
}

fn bind_boxes(r: Records<'_>, model: u32, chunk: Span, frames: u32) -> Result<(), Error> {
    let count = r.u32(chunk.key + 8);
    let stride = frames * 16;
    // Each part stores all its poses together, with the outer envelope first.
    if stride == 0 || count == 0 || count > (chunk.span - 16) / stride {
        return Err(Error::Boxes);
    }
    r.set_u32(model + BOXES, chunk.key + 8);
    r.set_u32(chunk.key + 12, stride);
    Ok(())
}

fn bind_joints(
    r: Records<'_>,
    model: u32,
    parts: &Parts,
    frames: u32,
    available: [u32; 2],
) -> Result<(), Error> {
    let pose = parts.poses.as_ref().ok_or(Error::Articulated)?;
    let hierarchy = parts.hierarchy.as_ref().ok_or(Error::Articulated)?;
    let samples = (pose.end - pose.start) / 2;
    let mut part = hierarchy.start;
    while hierarchy.end - part >= Joint::BYTES {
        let joint = Joint(part);
        if joint.slot(r) >= MATRIX_CAPACITY {
            return Err(Error::Articulated);
        }
        for (range, source) in [joint.normals(r), joint.points(r)]
            .into_iter()
            .zip(available)
        {
            // Empty ranges produce no writes. A nonempty range must fit
            // both its source block and its transformed output.
            if !range.is_empty() && range.end > source.min(POINT_CAPACITY) {
                return Err(Error::Articulated);
            }
        }
        for axis in 0..6 {
            if joint.indexed(r, axis) && u32::from(joint.field(r, axis)) + frames > samples {
                return Err(Error::Articulated);
            }
        }
        if joint.last(r) {
            r.set_u32(model + HIERARCHY, hierarchy.start);
            r.set_u32(model + POSES, pose.start);
            return Ok(());
        }
        part += Joint::BYTES;
    }
    Err(Error::Articulated)
}

fn check_projection(
    r: Records<'_>,
    model: u32,
    parts: &Parts,
    frames: u32,
    articulated: bool,
) -> Result<(), Error> {
    let points = r.u32(model + VERTICES);
    if articulated {
        let normals = r.u32(model + NORMALS);
        let counts = [normals, points].map(|table| r.u32(r.u32(table + 4)));
        bind_joints(r, model, parts, frames, counts)?;
    } else {
        // A rigid model projects every vertex, but reads normals directly
        // from the file. Some valid normal arrays exceed the scratch size.
        for frame in 0..frames {
            if r.u32(r.u32(points + 4 + 4 * frame)) > POINT_CAPACITY {
                return Err(Error::Geometry);
            }
        }
    }
    Ok(())
}

fn bind_materials(r: Records<'_>, data: Range<u32>) -> Result<command::Materials, Error> {
    let mut materials = command::Materials::new(data.end - data.start);
    let mut key = data.start;
    while key < data.end {
        match r.u8(key) {
            0 | 1 if data.end - key >= 4 => key += 4,
            2 | 3 if data.end - key >= 16 => {
                materials.texture(key - data.start);
                let index = r.u32(key + 12);
                if index >= (POINTS - SHEETS) / 4 {
                    return Err(Error::Sheet);
                }
                r.set_u32(key + 12, r.u32(SHEETS + 4 * index));
                if r.u8(key) == 3 {
                    r.set_u8(key, 0);
                }
                key += 16;
            }
            _ => return Err(Error::Material),
        }
    }
    Ok(materials)
}

fn publish_list(r: Records<'_>, head: u32, key: u32) {
    r.set_u32(key, r.u32(head));
    r.set_u32(head, key);
}

pub fn install(r: Records<'_>, item: u32) -> Result<(), Error> {
    let mut tables = geometry::Tables::new();
    let mut parts = Parts::read(r, item, &mut tables)?;
    let model = parts.model.ok_or(Error::Required)?;
    let features = r.u32(model + FEATURES);
    let frames = features & 0xffff;
    // Articulated models keep one geometry frame. Their joints still
    // sample the full number of poses stored in the model header.
    let articulated = features & ARTICULATED != 0;
    let geometry_frames = if articulated { 1 } else { frames };
    let links = parts.links.take().ok_or(Error::Required)?;
    let data = parts.materials.take().ok_or(Error::Required)?;
    let link_bytes = links.end - links.start;
    if link_bytes < 4 || r.u32(links.start) > (link_bytes - 4) / COMMAND_BYTES {
        return Err(Error::Commands);
    }
    bind_boxes(r, model, parts.boxes.take().ok_or(Error::Required)?, frames)?;
    r.set_u32(model + MATERIALS, data.start);
    r.set_u32(model + LINKS, links.start);
    for field in [NORMALS, VERTICES, RADII] {
        tables.bind(r, model + field, geometry_frames, field == RADII)?;
    }
    check_projection(r, model, &parts, frames, articulated)?;
    let records = bind_materials(r, data.clone())?;
    command::check(r, model, geometry_frames, !articulated, &records)?;
    if let Some(chunk) = &parts.channels {
        materials::bind(r, chunk, data).ok_or(Error::Channels)?;
    }
    if let Some(palette) = &parts.palette {
        // The palette points past the command count. Every repeat uses
        // the first stored color key, never a successive command selector.
        if (r.u32(palette.key + 8) as i32) > 0
            && (palette.span < 20
                || 12 + COMMAND_BYTES * u32::from(r.u8(palette.key + 12)) > link_bytes)
        {
            return Err(Error::Palette);
        }
        r.set_u32(palette.key + 4, links.start + 4);
    }

    // Once linked into either live list, the descriptor must not fail.
    if let Some(chunk) = parts.channels {
        r.set_u32(model + CHANNELS, chunk.key);
        r.set_u32(model + FEATURES, features | HAS_CHANNELS);
        publish_list(r, materials::MODEL_SURFACES, chunk.key);
    } else {
        r.set_u32(model + CHANNELS, 0);
        r.set_u32(model + FEATURES, features & !HAS_CHANNELS);
    }
    if let Some(palette) = parts.palette {
        publish_list(r, materials::MODEL_PALETTES, palette.key);
    }
    r.set_u32(model + CLIPS, parts.clips);
    r.set_u32(model + SHADE, parts.shade);
    r.set_u32(item, model);
    descriptors::publish(r, item);
    Ok(())
}
