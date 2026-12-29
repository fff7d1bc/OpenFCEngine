use super::super::material::{Painter, Raster::*, Scan::*, route};
use Painter::{Raster as Fan, Scan as Whole};

#[test]
fn all_flag_and_selector_combinations_match_the_draw_table() {
    // The five columns are flag off, then flag on with selectors 0..3.
    // Other selector bytes take column zero within the enabled group.
    let flat = [
        Whole(Flat),
        Whole(Tint),
        Whole(Flat),
        Whole(Tint),
        Whole(Tint),
    ];
    let shade = [
        Whole(Shade),
        Fan(Subtract),
        Whole(Shade),
        Fan(Add),
        Fan(Subtract),
    ];
    let fixed = [
        Fan(super::super::material::Raster::Texture),
        Fan(Marker),
        Fan(Marker),
        Fan(TextureAdd),
        Fan(TextureSubtract),
    ];
    let modulate = [
        Whole(Modulate),
        Fan(TintSubtract),
        Whole(Modulate),
        Fan(TintAdd),
        Fan(TintSubtract),
    ];
    let banked = [
        Fan(Bank),
        Fan(BankMarker),
        Fan(BankMarker),
        Fan(BankAdd),
        Fan(BankSubtract),
    ];
    let texture = Whole(super::super::material::Scan::Texture);
    let light = [Fan(Lit), texture, Fan(Lit), Fan(LitAdd), texture];
    let bytes = [
        Whole(Byte),
        Fan(TintSubtract),
        Whole(Byte),
        Fan(TintAdd),
        Fan(TintSubtract),
    ];
    let rows = [
        (flat, fixed),
        (flat, fixed),
        (flat, fixed),
        (flat, modulate),
        (flat, banked),
        (shade, light),
        (flat, bytes),
        (flat, bytes),
    ];
    for style in 0..=255 {
        for blend in 0..=255 {
            let column = if style & 8 == 0 {
                0
            } else if blend > 3 {
                1
            } else {
                blend as usize + 1
            };
            let (solid, indexed) = rows[(style as usize >> 4) & 7];
            for format in [0, 3, 7, 0x83, 0x87, 255] {
                let expected = if style < 128 {
                    Some(solid[column])
                } else {
                    match format {
                        3 => Some(Whole(Nibbles)),
                        7 => Some(indexed[column]),
                        _ => None,
                    }
                };
                assert_eq!(
                    route(style, format, blend),
                    expected,
                    "style {style:02x} format {format} blend {blend}"
                );
            }
        }
    }
}
