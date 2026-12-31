//! The world draws at quarter pixels, panels at full pixels and HUD
//! labels at half pixels. Preserve each producer's own rounding.
#![forbid(unsafe_code)]
use crate::{
    actors::{
        CLOCK, PLAYER_COUNT, SESSION, SESSION_MODE,
        pilots::{ACTIONS, BLOCK, INDEX as SLOT_INDEX},
    },
    input::{Actions, keyboard::BUTTONS},
    mission::phase::{PHASE, PLAY},
    records::Records,
    render::{
        packet::{BLEND, COMMAND, FORMAT, PALETTE, PIXELS, Packet, SLOT},
        projection::SPLIT,
    },
};

pub mod font;
mod marks;
mod meters;
pub mod radar;
pub mod radio;
pub mod results;
mod score;
pub mod tactical;
pub use meters::panel;
pub use score::draw;

pub trait Anchors {
    fn side(&self, side: i32);
}

use crate::actors::CAPTAIN;
use crate::mission::level::PALETTE as COLOURS;
const MARKERS: u32 = 768;
use crate::render::packet::VIEW_INDEX as DRAW_VIEW;
use crate::stream::portrait::{PENDING, RADIO_FRAME};

/// The selected pilot gets the single-screen layout. Geometry, contacts
/// and camera controls still see the original two-player projection.
pub(crate) fn half_screen(r: Records<'_>) -> bool {
    use crate::render::wide::{PilotView, pilot_view};
    r.u8(SPLIT) != 0 && pilot_view(r) != PilotView::Selected
}

fn player(r: Records<'_>, actor: u32) -> u32 {
    r.u32(actor + BLOCK)
}
fn slot(r: Records<'_>, actor: u32) -> u8 {
    r.u8(player(r, actor) + SLOT_INDEX)
}
fn colour(r: Records<'_>, index: u8) -> u32 {
    r.u32(COLOURS + 4 * u32::from(index & 31))
}
fn half(r: Records<'_>, at: u32) -> i32 {
    i32::from(r.u16(at) as i16)
}
fn start(r: Records<'_>, command: u8) -> Packet {
    let packet = Packet::allocate(r);
    r.set_u32(packet.0, 0);
    r.set_u8(packet.0 + COMMAND, command);
    packet
}
fn triple(r: Records<'_>, at: u32, colour: [u8; 3]) {
    for (i, c) in colour.into_iter().enumerate() {
        r.set_u8(at + 1 + i as u32, c);
    }
}

pub(crate) fn actions(r: Records<'_>, pilot: u32, slot: u32) -> u32 {
    let actions = Actions::from_published(r.u32(BUTTONS + 4 * slot)).0;
    r.set_u32(pilot + ACTIONS, actions);
    actions
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{
        records::fixture,
        render::{
            effects::Projection,
            packet::{BYTES, CURSOR},
        },
        terrain::GRID,
    };
    struct Screen;
    impl Anchors for Screen {
        fn side(&self, _: i32) {}
    }
    impl Projection for Screen {
        fn points(&self, _: Records<'_>, _: &mut [[i16; 3]], _: &mut [u8]) {
            unreachable!()
        }
        fn mesh(&self, _: Records<'_>, _: u32, _: u32, _: u32) {
            unreachable!()
        }
    }
    impl radio::Speech for Screen {
        fn destination(&self) -> crate::stream::portrait::Destination {
            crate::stream::portrait::Destination::Unassigned
        }
        fn event(&self, key: u32) {
            assert_eq!(key, 129);
        }
        fn key(&self) -> u32 {
            81
        }
        fn frame(&self, _: Records<'_>) -> u32 {
            123
        }
        fn palette(&self, _: Records<'_>) -> u32 {
            456
        }
    }
    impl tactical::Surface for Screen {
        fn section(&self, _: Records<'_>, section: u32) {
            assert_eq!(section, 0x501000);
        }
        fn material(&self, _: Records<'_>, _: u32, _: u32, _: u32, _: u32, _: &[[u16; 2]; 4]) {
            unreachable!()
        }
    }
    #[test]
    fn software_portraits_advance_four_strips_and_a_quiet_phase_queues_no_hud() {
        fixture(0x480000, 0xa0000, |r| {
            let base = 0x504000;
            r.set_u32(CURSOR, base);
            draw(r, &Screen, 0);
            assert_eq!(r.u32(CURSOR), base);
            r.set_u32(PHASE, PLAY);
            r.set_u32(PENDING, 129);
            r.set_u32(PLAYER_COUNT, 1);
            radio::update(r, &Screen, true);
            assert_eq!(r.u32(PENDING), 0);
            assert_eq!(r.u32(CURSOR), base + 4 * BYTES);
            for i in 0..4 {
                let p = Packet(base + BYTES * i);
                assert_eq!(r.u16(p.xy(0) + 2), 380 + 24 * i as u16);
                assert_eq!(r.u32(p.0 + PALETTE), 456);
                assert_eq!(r.u32(p.0 + PIXELS), 123);
            }
        });
    }
    #[test]
    fn the_selected_portrait_includes_both_halves_of_each_strip() {
        fixture(0x480000, 0xa0000, |r| {
            r.set_u32(PLAYER_COUNT, 2);
            r.set_u32(PHASE, PLAY);
            r.set_u8(SPLIT, 1);
            r.set_u32(RADIO_FRAME, 123);
            let base = 0x504000;
            for view in 0..2 {
                r.set_u32(DRAW_VIEW, view);
                for focus in [Some(view), Some(1 - view), None] {
                    r.set_local(focus, None);
                    r.set_u32(CURSOR, base);
                    radio::draw(r, &Screen, view);
                    assert_eq!(r.u32(CURSOR), base + 4 * BYTES);
                    let (x, start, width) = if focus == Some(view) {
                        (508, 0, 63)
                    } else if view == 0 {
                        (256, 0, 32)
                    } else {
                        (0, 32, 31)
                    };
                    for i in 0..4 {
                        let packet = Packet(base + i * BYTES);
                        assert_eq!(r.u16(packet.xy(0)), x);
                        assert_eq!(r.u8(packet.uv(0)), start + 64 * i as u8);
                        assert_eq!(r.u8(packet.uv(0) + 2), width);
                    }
                }
            }
        });
    }
    #[test]
    fn an_empty_tactical_grid_still_emits_the_radar_window() {
        fixture(0x480000, 0xa0000, |r| {
            r.set_u32(GRID, 0x500000);
            r.set_u32(0x500004, 8);
            r.set_u32(0x4a3060, 0x500400);
            r.set_u32(0x500400, 0x501000);
            r.set_u32(CURSOR, 0x504000);
            r.set_u32(0x502000 + BLOCK, 0x503000);
            for axis in [radar::LOW_Z, radar::LOW_X] {
                r.set_u32(axis + 4, 0x100000);
            }
            for axis in [0x505000, 0x505008] {
                r.set_u32(axis, 0x40000);
            }
            tactical::draw(r, &Screen, 0x502000, 0x505000);
            assert_eq!(r.u32(CURSOR), 0x504000 + BYTES);
        });
    }
}
