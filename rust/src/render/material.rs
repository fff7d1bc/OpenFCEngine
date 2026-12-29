//! Meshes and loose faces share a texture layout but publish their
//! command bytes at different times. A loose face carries one normal
//! even when the original mesh lit every corner independently.
use super::{
    model::LIGHT,
    packet::{self, Packet},
};
use crate::{
    contacts::{packed, vector},
    geometry::Vec3,
    mission::level::UV_SHIFT,
    records::Records,
};

#[cfg(test)]
mod tests;

pub const DEPTH_BIAS: i32 = 256;
pub const RGB_PALETTE: u32 = 0x4000;
const TEXTURED: u8 = 0x80;

use crate::catalogue::models::command::Shade;

impl Shade {
    fn surface_command(self, command: u8, tinted: bool) -> u8 {
        let flags = command & 0x8f;
        match self {
            Self::FlatMono if !tinted => flags | 0x20,
            Self::FlatMono | Self::FlatRgb => flags | 0x30,
            Self::FaceMono if tinted => flags | 0x30,
            Self::VertexMono if tinted => flags | 0x50,
            Self::Special => flags | 0x38,
            _ => command,
        }
    }
}

fn lit(normal: Vec3, light: Vec3, colour: u32, rgb: bool) -> u32 {
    let dot = normal
        .into_iter()
        .zip(light)
        .fold(0i32, |sum, (a, b)| sum.wrapping_add(a.wrapping_mul(b)));
    if dot < 0 {
        return if rgb { 0x202020 } else { 32 };
    }
    let intensity = (dot >> 16) as u32;
    let channel = |c: u32| (32 + ((intensity * (c & 255)) >> 12)).min(255);
    if rgb {
        channel(colour) | (channel(colour >> 8) << 8) | (channel(colour >> 16) << 16)
    } else {
        channel(colour)
    }
}

fn colour(
    r: Records<'_>,
    field: u32,
    material: u32,
    shade: Shade,
    tinted: bool,
    normal: impl FnOnce() -> Vec3,
) {
    let rgb = shade.rgb();
    let mut value = if rgb {
        r.u32(material)
    } else {
        u32::from(r.u8(material + 1))
    };
    if shade.lit() {
        value = lit(normal(), vector(r, LIGHT), value, rgb);
    }
    if rgb {
        r.set_u32(field, value);
        if tinted {
            for i in [2, 3] {
                r.set_u8(field + i, r.u8(field + i) >> 1);
            }
        }
    } else if tinted {
        // The tint expands an intensity into the high three bytes.
        // Leave the original low byte in a reused slot alone.
        r.set_u8(field + 1, value as u8);
        r.set_u8(field + 3, (value as u8) >> 1);
        r.set_u8(field + 2, (value as u8) >> 1);
    } else {
        r.set_u8(field, value as u8);
    }
}

pub(super) fn image(r: Records<'_>, packet: Packet, image: u32) {
    r.set_u8(
        packet.0 + packet::FORMAT,
        ((r.u32(image + 36) >> 16) & 15) as u8,
    );
    r.set_u32(packet.0 + packet::PIXELS, r.u32(image + 40));
    r.set_u8(packet.0 + packet::SLOT, r.u8(image + 36));
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum Source {
    Mesh,
    Fragment,
}

fn texture(r: Records<'_>, packet: Packet, material: u32, command: u8, source: Source) {
    let fragment = source == Source::Fragment;
    let textured = command & TEXTURED != 0;
    if !fragment || !textured {
        r.set_u8(packet.0 + packet::COMMAND, command);
    }
    if !textured {
        return;
    }

    let sheet = r.u32(material + 12);
    if fragment {
        r.set_u32(packet.0 + packet::PALETTE, r.u32(sheet + 48));
    }
    image(r, packet, sheet);
    if !fragment {
        let palette = r.u32(sheet + 48);
        r.set_u32(packet.0 + packet::PALETTE, palette);
        if matches!(
            Shade::from_command(command),
            Shade::FaceRgb | Shade::VertexRgb | Shade::Special
        ) {
            r.set_u32(
                packet.0 + packet::PALETTE,
                palette.wrapping_add(RGB_PALETTE),
            );
        }
    }
    let mut shift = r.u16(UV_SHIFT);
    if shift == 0 {
        for offset in [0, 4] {
            r.set_u32(packet.0 + packet::UV + offset, r.u32(material + 4 + offset));
        }
        if fragment {
            r.set_u8(packet.0 + packet::COMMAND, command);
        }
    } else {
        // Each pair wraps independently and may overlap the shift word.
        // A fragment publishes the command just before its last UV pair.
        for i in 0..4 {
            let pair = r.u16(material + 4 + 2 * i);
            if i != 0 {
                shift = r.u16(UV_SHIFT);
            }
            if fragment && i == 3 {
                r.set_u8(packet.0 + packet::COMMAND, command);
            }
            r.set_u16(packet.uv(i), pair.wrapping_add(shift));
        }
    }
}

pub(super) fn surface(
    r: Records<'_>,
    command: u32,
    packet: Packet,
    materials: u32,
    normals: u32,
    tinted: bool,
) {
    let word = r.u32(command);
    let material = materials + (word >> 16);
    let shade = Shade::from_command(word as u8);
    r.set_u8(
        packet.0 + packet::BLEND,
        if shade == Shade::Special { 2 } else { 1 },
    );
    if shade != Shade::Keep {
        let count = if matches!(shade, Shade::VertexMono | Shade::VertexRgb) {
            word & 7
        } else {
            1
        };
        // Read the material anew for every corner. The last corner is
        // stored first and can affect a subsequent sample.
        for i in (0..count).rev() {
            colour(r, packet.colour(i), material, shade, tinted, || {
                packed(r, normals + 8 * u32::from(r.u8(command + 8 + i)))
            });
        }
    }
    texture(
        r,
        packet,
        material,
        shade.surface_command(word as u8, tinted),
        Source::Mesh,
    );
}

pub fn fragment(
    r: Records<'_>,
    corners: u32,
    command: u8,
    material: u32,
    points: &[[i16; 3]; 5],
) -> bool {
    if !matches!(corners, 3 | 4) {
        return false;
    }
    let packet = Packet::allocate(r);
    let mut depths = [0; 4];
    for i in 0..corners {
        let [x, y, z] = points[i as usize].map(i32::from);
        packet.set_xy(r, i, [x, y]);
        depths[i as usize] = z;
    }
    let depth = packet::polygon_depth(corners, depths) - DEPTH_BIAS;
    r.set_u32(packet.0, depth as u32);
    let shade = Shade::from_command(command);
    r.set_u8(
        packet.0 + packet::BLEND,
        if shade == Shade::Special { 2 } else { 1 },
    );
    if shade != Shade::Keep {
        colour(r, packet.colour(0), material, shade, false, || {
            points[4].map(i32::from)
        });
    }
    texture(r, packet, material, command, Source::Fragment);
    true
}
