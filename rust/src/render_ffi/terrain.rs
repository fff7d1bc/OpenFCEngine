//! The terrain writer and its depth observer share a single visit to each
//! section. Every accepted face uses the live packed corner depths.
#[cfg(feature = "module-tests")]
use crate::records::enter;
use crate::{
    geometry::Basis,
    records::Records,
    render::{
        packet::Packet,
        terrain::{self, Screen},
    },
};
#[cfg(not(feature = "module-tests"))]
use crate::{
    mission::phase::{PHASE, PLAY},
    render::{overlay::Frame, wide},
};

#[cfg(not(feature = "module-tests"))]
struct Display<'a, 'r> {
    frame: &'a mut Frame,
    r: Records<'r>,
    expanded: bool,
    enabled: bool,
    failed: bool,
}
#[cfg(not(feature = "module-tests"))]
impl Screen for Display<'_, '_> {
    fn begin(&mut self, z: u32, x: u32, table: u32) {
        self.frame.begin(self.expanded, self.enabled, z, x, table);
    }
    fn section(&mut self, section: u32, points: u32, origin: u32) {
        self.frame.section(section, points, origin);
    }
    fn room(&mut self, r: Records<'_>) -> bool {
        if self.expanded && !wide::room(r, 1) {
            self.failed = true;
        }
        !self.failed
    }
    fn face(&mut self, packet: Packet, corners: [u32; 4], flowing: bool) {
        self.frame.face(self.r, packet.0, corners, flowing);
    }
}

#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_shadow_begin(z: u32, x: u32, table: u32);
    fn fc_shadow_section(samples: u32, points: u32, origin: u32);
    fn fc_shadow_face(packet: u32, a: u32, b: u32, c: u32, d: u32);
}

#[cfg(feature = "module-tests")]
struct Fixture;
#[cfg(feature = "module-tests")]
impl Screen for Fixture {
    fn begin(&mut self, z: u32, x: u32, table: u32) {
        unsafe { fc_shadow_begin(z, x, table) }
    }
    fn section(&mut self, section: u32, points: u32, origin: u32) {
        unsafe { fc_shadow_section(section, points, origin) }
    }
    fn room(&mut self, _: Records<'_>) -> bool {
        unsafe { super::fc_wide_packet_room() != 0 }
    }
    fn face(&mut self, packet: Packet, [a, b, c, d]: [u32; 4], _: bool) {
        unsafe { fc_shadow_face(packet.0, a, b, c, d) }
    }
}

pub(super) fn draw(r: Records<'_>, z: u32, x: u32, table: u32, basis: &Basis, margin: u32) -> bool {
    #[cfg(not(feature = "module-tests"))]
    {
        let expanded = super::wide::running();
        let enabled = !expanded && super::wide::capturing() && r.u32(PHASE) == PLAY;
        super::overlay::with(|frame| {
            let mut screen = Display {
                frame,
                r,
                expanded,
                enabled,
                failed: false,
            };
            terrain::draw(r, &mut screen, z, x, table, basis, margin);
            !screen.failed
        })
    }
    #[cfg(feature = "module-tests")]
    {
        terrain::draw(r, &mut Fixture, z, x, table, basis, margin);
        true
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_prepare_terrain(z: u32, x: u32, table: u32, scaled: *mut Basis) {
    // SAFETY: the fixture supplies storage for one camera basis.
    unsafe {
        enter(|r| {
            terrain::prepare_original(r, z, x, table, |matrix| scaled.write_unaligned(matrix))
        })
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_draw_terrain(z: u32, x: u32, table: u32, basis: *const Basis) {
    // SAFETY: the fixture owns the table and prepared basis.
    unsafe {
        enter(|r| {
            draw(
                r,
                z,
                x,
                table,
                &basis.read_unaligned(),
                super::fc_wide_margin() as u32,
            );
        })
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn real_tactical_material(
    packet: u32,
    section: u32,
    command: u32,
    tile: u32,
    xy: *const [u16; 8],
) {
    // SAFETY: the tactical map supplies four pairs of local coordinates
    // and a packet allocated for this face.
    unsafe {
        enter(|r| {
            terrain::material(
                r,
                Packet(packet),
                section,
                command,
                tile,
                Some(&xy.read_unaligned()),
            )
        })
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_check_terrain_rows(mask: u32, output: *mut [u32; 17]) -> u32 {
    let mut rows = [0; 17];
    let mut count = 0;
    terrain::visit_corners(mask, |row, col| {
        rows[row as usize] |= 1 << col;
        count += 1;
    });
    // SAFETY: the example supplies one word for every corner row.
    unsafe { output.write_unaligned(rows) }
    count
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_terrain_tiles(mask: u32) -> u32 {
    if mask & 1 == 0 {
        0
    } else {
        terrain::tiles(mask)
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_terrain_side(word: u32, side: i32) -> i32 {
    terrain::face_visible(word, side).into()
}
