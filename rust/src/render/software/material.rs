//! A texture format and a blend request only have meaning for particular
//! materials. Keep the two painters separate. The scanline painter walks
//! the whole polygon, while the rasterizer fans it out into triangles.
pub(super) const TEXTURED: u8 = 0x80;
pub(super) const BLENDING: u8 = 8;
const LIGHT: u8 = 0x50;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum Scan {
    Flat,
    Tint,
    Shade,
    Texture,
    Nibbles,
    Byte,
    Modulate,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub(super) enum Raster {
    Add,
    Subtract,
    Texture,
    Marker,
    TextureAdd,
    TextureSubtract,
    TintAdd,
    TintSubtract,
    Bank,
    BankMarker,
    BankAdd,
    BankSubtract,
    Lit,
    LitAdd,
    #[cfg(test)]
    White,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum Painter {
    Scan(Scan),
    Raster(Raster),
}

pub(super) fn route(style: u8, format: u8, blend: u8) -> Option<Painter> {
    use Painter::{Raster as Fan, Scan as Whole};
    use Raster::*;
    let level = style & 0x70;
    let requested = style & BLENDING != 0;
    let mixed = requested && blend != 1;
    let add = blend == 2;
    if style & TEXTURED == 0 {
        return Some(match (level, mixed) {
            (LIGHT, true) => Fan(if add { Add } else { Subtract }),
            (LIGHT, false) => Whole(Scan::Shade),
            (_, true) => Whole(Scan::Tint),
            (_, false) => Whole(Scan::Flat),
        });
    }
    match format {
        3 => return Some(Whole(Scan::Nibbles)),
        7 => {}
        _ => return None,
    }
    // A banked texture treats zero and one alike. Both request marker
    // transparency when the flag is on. Outside banks, one disables mixing.
    Some(match level {
        0..=0x20 => Fan(match (requested, blend) {
            (false, _) => Texture,
            (_, 2) => TextureAdd,
            (_, 3) => TextureSubtract,
            _ => Marker,
        }),
        0x40 => Fan(match (requested, blend) {
            (false, _) => Bank,
            (_, 2) => BankAdd,
            (_, 3) => BankSubtract,
            _ => BankMarker,
        }),
        LIGHT if !mixed => Fan(Lit),
        LIGHT if add => Fan(LitAdd),
        LIGHT => Whole(Scan::Texture),
        _ if mixed => Fan(if add { TintAdd } else { TintSubtract }),
        0x30 => Whole(Scan::Modulate),
        _ => Whole(Scan::Byte),
    })
}
