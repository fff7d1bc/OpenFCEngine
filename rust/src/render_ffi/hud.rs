//! The wide renderer and session observe the HUD. Terrain, stream and
//! text share the current visit.
use super::effects::Display;
use crate::{hud, records::Records};

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_wide_hud_next(side: i32);
    #[cfg(feature = "module-tests")]
    fn fc_tactical_material(
        packet: u32,
        section: u32,
        command: u32,
        tile: u32,
        corners: *const [[u16; 2]; 4],
    );
}
impl hud::Anchors for Display {
    fn side(&self, side: i32) {
        #[cfg(not(feature = "module-tests"))]
        super::wide::hud_next(side);
        #[cfg(feature = "module-tests")]
        // SAFETY: the fixture observes the next run of HUD packets.
        unsafe {
            fc_wide_hud_next(side)
        }
    }
}

impl hud::radio::Speech for Display {
    fn destination(&self) -> crate::stream::portrait::Destination {
        crate::stream_ffi::STREAM.with(|s| s.published_destination())
    }
    fn event(&self, key: u32) {
        crate::sound::event(key, 0)
    }
    #[cfg(not(feature = "module-tests"))]
    fn key(&self) -> u32 {
        crate::stream_ffi::speech_key()
    }
    #[cfg(not(feature = "module-tests"))]
    fn frame(&self, r: Records<'_>) -> u32 {
        crate::stream_ffi::radio_frame(r)
    }
    #[cfg(not(feature = "module-tests"))]
    fn palette(&self, r: Records<'_>) -> u32 {
        crate::stream_ffi::palette(r)
    }
    #[cfg(feature = "module-tests")]
    fn key(&self) -> u32 {
        unsafe extern "C" {
            fn fc_stream_speech_key() -> u32;
        }
        unsafe { fc_stream_speech_key() }
    }
    #[cfg(feature = "module-tests")]
    fn frame(&self, _: Records<'_>) -> u32 {
        unsafe extern "C" {
            fn fc_stream_radio_frame() -> u32;
        }
        unsafe { fc_stream_radio_frame() }
    }
    #[cfg(feature = "module-tests")]
    fn palette(&self, _: Records<'_>) -> u32 {
        unsafe extern "C" {
            fn fc_stream_palette() -> u32;
        }
        unsafe { fc_stream_palette() }
    }
}

impl hud::tactical::Surface for Display {
    #[cfg(not(feature = "module-tests"))]
    fn section(&self, r: Records<'_>, section: u32) {
        crate::terrain::lighting::select(r, section);
    }
    #[cfg(feature = "module-tests")]
    fn section(&self, _: Records<'_>, section: u32) {
        unsafe extern "C" {
            fn trap_terrain_section_effects(section: u32);
        }
        unsafe { trap_terrain_section_effects(section) }
    }
    #[cfg(not(feature = "module-tests"))]
    fn material(
        &self,
        r: Records<'_>,
        packet: u32,
        section: u32,
        command: u32,
        tile: u32,
        corners: &[[u16; 2]; 4],
    ) {
        let xy = core::array::from_fn(|i| corners[i / 2][i & 1]);
        crate::render::terrain::material(
            r,
            crate::render::packet::Packet(packet),
            section,
            command,
            tile,
            Some(&xy),
        );
    }
    #[cfg(feature = "module-tests")]
    fn material(
        &self,
        _: Records<'_>,
        packet: u32,
        section: u32,
        command: u32,
        tile: u32,
        corners: &[[u16; 2]; 4],
    ) {
        // SAFETY: the encoder reads eight contiguous halves and retains no pointer.
        unsafe { fc_tactical_material(packet, section, command, tile, corners) }
    }
}

pub(crate) fn board(r: Records<'_>, input: &mut hud::results::AgreedInput) {
    // SAFETY: notify the session before the first score or input read.
    crate::lifecycle::scoreboard();
    #[cfg(feature = "module-tests")]
    let ballot = false;
    #[cfg(not(feature = "module-tests"))]
    let ballot = crate::lan_ffi::reserved() || crate::replay_ffi::reader::visit::recorded_ballot();
    let won = hud::results::board(r, ballot.then_some(input), |bytes| {
        crate::pool_ffi::storage::allocate(bytes, crate::pool::Route::Actor)
    });
    if !ballot {
        crate::frontend_ffi::show_results(r, won);
    }
}
