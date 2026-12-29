//! A light observer reads the newly reserved billboard in the stock
//! view. Extra decals use the separate packet budget of the wider view.
use super::effects::Display;
#[cfg(feature = "module-tests")]
use crate::records::enter;
use crate::{records::Records, sprites::draw};

impl draw::Screen for Display {
    #[cfg(not(feature = "module-tests"))]
    fn room(&self, r: Records<'_>) -> bool {
        crate::render::wide::room(r, 1)
    }
    #[cfg(feature = "module-tests")]
    fn room(&self, _: Records<'_>) -> bool {
        // SAFETY: this fixture reports whether another decal fits.
        unsafe { super::fc_wide_packet_room() != 0 }
    }
    #[cfg(not(feature = "module-tests"))]
    fn light(&self, r: Records<'_>, node: u32, row: u32, column: u32) {
        super::overlay::observe(|frame| frame.fire.sprite(r, node, row, column));
    }
    #[cfg(feature = "module-tests")]
    fn light(&self, _: Records<'_>, node: u32, row: u32, column: u32) {
        unsafe extern "C" {
            fn fc_light_sprite(node: u32, row: u32, column: u32);
        }
        // SAFETY: this sprite and its packet remain live until the cell walk ends.
        unsafe { fc_light_sprite(node, row, column) }
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_draw_sprites(column: u32, row: u32, visibility: u32) {
    // SAFETY: the renderer lends the viewport and its complete tile table.
    unsafe { enter(|r| draw::visible(r, &Display, column, row, visibility)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(export_name = "fc_check_draw_margin_decals")]
extern "C" fn fc_draw_margin_decals(column: u32, row: u32, mask: u32, margin: u32) {
    // SAFETY: the wider view has installed its own arena and camera.
    unsafe { enter(|r| draw::margin(r, &Display, column, row, mask, margin)) }
}
