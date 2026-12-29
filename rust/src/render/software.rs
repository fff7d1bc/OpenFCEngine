//! Original draw list and software surface. Both renderers see the same
//! linked packets before software projection changes their coordinates.
pub mod submit;
use crate::records::Records;

pub(crate) const REQUEST: u32 = 0x511e58;
pub(crate) const BACK_BITS: u32 = 0x511f64;

pub(crate) const RECIP: u32 = 0x499b08;
pub(crate) const MULTIPLY: u32 = 0x48da20;
pub(crate) const WIDTH: u32 = 0x49fb70;
pub(crate) const HEIGHT: u32 = 0x49fb74;
pub(crate) const FRAME: u32 = 0x511dc4;
pub(crate) const FACE_WIDTH: u32 = 0x48c988;
pub(crate) const FACE_HEIGHT: u32 = 0x48c98c;
const FLOAT_WIDTH: u32 = 0x48c998;
const FLOAT_HEIGHT: u32 = 0x48c99c;

pub(crate) fn viewport(r: Records<'_>, width: u32, height: u32) {
    r.set_u32(WIDTH, width);
    r.set_u32(HEIGHT, height);
    r.set_u32(FACE_WIDTH, width);
    r.set_u32(FACE_HEIGHT, height);
    r.set_u32(FLOAT_WIDTH, (width as i32 as f32).to_bits());
    r.set_u32(FLOAT_HEIGHT, (height as i32 as f32).to_bits());
}

mod commands;
mod material;
mod pixels;
mod polygon;
mod primitives;
mod raster;
mod scan;
use crate::{
    render::{RGB565, packet::Packet},
    stream::portrait::texture_rows,
};
use commands::{Bounds, Command, scale};
use material::{Painter, Scan, TEXTURED, route};
pub(crate) use pixels::Target;
use polygon::Face;

pub(crate) const BACK_PITCH: u32 = 0x511f98;
pub(crate) const DESATURATE: u32 = 0x511f78;
const UV_SCALE: u32 = 0x4845f0;

fn set_clip(r: Records<'_>, cmd: &Command, mode: u32) {
    let a = cmd.corners[0];
    let x = scale(a.x, mode) as u32;
    let y = scale(a.y, mode) as u32;
    match cmd.style & 31 {
        8 => viewport(r, x, y),
        16 => {
            let offset = y
                .wrapping_mul(r.u32(BACK_PITCH))
                .wrapping_add(x.wrapping_mul(2));
            r.set_u32(FRAME, r.u32(BACK_BITS).wrapping_add(offset));
        }
        _ => {}
    }
}

#[derive(Debug)]
pub(crate) struct NeedsRgb565;

pub(crate) struct Polygon(Face, Painter);
impl Polygon {
    pub fn textured(&self) -> bool {
        self.0.style & TEXTURED != 0
    }
    pub fn width(&self) -> i32 {
        self.0.width
    }
    pub fn height(&self) -> i32 {
        self.0.height
    }
    pub fn paint(self, t: &Target<'_>) {
        self.0.draw(t, self.1);
    }
}

fn polygon(mut t: Target<'_>, cmd: Command, b: Bounds, image: u32) -> Result<(), NeedsRgb565> {
    if b.top >= t.height {
        return Ok(());
    }
    let Some(painter) = route(cmd.style, cmd.format, cmd.blend) else {
        return Ok(());
    };
    if !t.wide
        && matches!(
            painter,
            Painter::Scan(Scan::Nibbles | Scan::Modulate | Scan::Byte)
        )
    {
        return Err(NeedsRgb565);
    }
    let r = t.records;
    if cmd.style & TEXTURED != 0 {
        let Some(rows) = texture_rows(
            r,
            image,
            cmd.palette,
            cmd.pixels,
            cmd.style,
            cmd.format,
            cmd.slot,
        ) else {
            return Ok(());
        };
        t.rows = rows;
    }
    let face = Face {
        vertices: cmd.corners,
        bounds: b,
        style: cmd.style,
        blend: cmd.blend,
        width: t.width,
        height: t.height,
        uv_scale: f32::from_bits(r.u32(UV_SCALE)),
    };
    // A fan clips against the dimensions saved for the rasterizer.
    t.width = r.u32(FACE_WIDTH) as i32;
    t.height = r.u32(FACE_HEIGHT) as i32;
    crate::pixel_buffers::draw(t, Polygon(face, painter));
    Ok(())
}

fn paint(r: Records<'_>, p: Packet, mut cmd: Command, image: u32) -> Result<(), NeedsRgb565> {
    let mode = r.u32(REQUEST);
    let height = r.u32(HEIGHT) as i32;
    let Some(bounds) = cmd.prepare(mode, r.u8(DESATURATE) != 0, height) else {
        return Ok(());
    };
    cmd.write_back(r, p);
    match cmd.style & 7 {
        0 => {
            set_clip(r, &cmd, mode);
            return Ok(());
        }
        7 => return Ok(()),
        _ => {}
    }
    let target = Target {
        buffers: None,
        records: r,
        pixels: r.u32(FRAME),
        pitch: r.u32(BACK_PITCH),
        width: r.u32(WIDTH) as i32,
        height,
        wide: r.u8(RGB565) != 0,
        palette: cmd.palette,
        texture: cmd.pixels,
        rows: 0,
    };
    if bounds.count >= 3 {
        polygon(target, cmd, bounds, image)
    } else {
        primitives::draw(&target, &cmd, bounds, mode);
        Ok(())
    }
}

pub(crate) fn draw(r: Records<'_>, mut head: u32, image: u32) -> Result<(), NeedsRgb565> {
    while head != 0 {
        let packet = Packet(head);
        if let Some(cmd) = Command::read(r, packet) {
            paint(r, packet, cmd, image)?;
        }
        // Some commands change the list. Read the next link after painting.
        head = r.u32(head);
    }
    Ok(())
}

#[cfg(all(feature = "module-tests", not(test)))]
pub(crate) fn mode(style: u8, format: u8, blend: u8) -> i32 {
    if let Some(Painter::Raster(path)) = route(style, format, blend) {
        path as i32
    } else {
        -1
    }
}

#[cfg(all(feature = "module-tests", not(test)))]
pub(crate) use raster::top_index;

#[cfg(test)]
mod module_tests;
