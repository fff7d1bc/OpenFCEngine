use super::*;
use crate::{
    records::fixture,
    terrain::lighting::{BRIGHTNESS, SCROLL},
};

#[test]
fn edge_masks_keep_exact_edges_and_only_the_left_margin() {
    for center in [640, 1280] {
        for margin in [0, 128, 214, 256, 427] {
            for (x, h) in [
                (-margin - 1, 52),
                (-margin, 50),
                (2 * center + margin - 1, 50),
                (2 * center + margin, 56),
            ] {
                for (y, v) in [(-1, 28), (0, 14), (1919, 14), (1920, 44)] {
                    assert_eq!(mask(x, y, center, margin), h & v);
                }
            }
        }
    }
}

#[test]
fn full_palette_has_two_brightness_levels() {
    for packed in 0..=u16::MAX {
        let scale = if packed & 0x8000 == 0 { 4 } else { 8 };
        let expected = [10, 5, 0].map(|i| (((packed >> i) & 31) * scale) as u8);
        assert_eq!(material::colour(packed), expected);
    }
}

const BASE: u32 = 0x4a0000;
const SECTION: u32 = BASE + 0x4000;
const SHEET: u32 = BASE + 0x5000;
const UV: u32 = BASE + 0x5100;
const ENTRY: u32 = BASE + 0x5200;
const PACKET: Packet = Packet(BASE + 0x5300);

fn fixture_material(r: Records<'_>) {
    r.set_u32(SECTION, BASE + 0x5500);
    r.set_u32(SECTION + 4, ENTRY);
    r.set_u32(SECTION + 8, UV);
    for i in 0..8 {
        r.set_u32(level::SHEETS + 4 * i, SHEET);
    }
    r.set_u32(SHEET + 36, 0x00070009);
    r.set_u32(SHEET + 40, 0x12345678);
    r.set_u32(SHEET + 48, 0x76543210);
    for i in 0..256 {
        r.set_u8(BRIGHTNESS + i, i as u8);
    }
}

#[test]
fn scrolling_surfaces_need_grid_lighting_blending_and_moving_uvs() {
    fixture(BASE, 0x80000, |r| {
        fixture_material(r);
        let face = |mesh: u32| (6 << 21) | (mesh << 15);
        for (word, expected) in [
            (0xfe00, true),  // quad
            (0xde00, true),  // triangle
            (0x7e00, false), // same packet but static vertex colours
            (0xf600, false), // no scrolling
            (0xee00, false), // opaque
        ] {
            r.set_u16(ENTRY + 6, word);
            assert_eq!(material::scrolling_surface(r, SECTION, face(70)), expected);
            assert!(!material::scrolling_surface(r, SECTION, face(71)));
        }
    });
}

#[test]
fn map_and_world_share_the_material_but_snapshot_different_uv_counts() {
    fixture(BASE, 0x80000, |r| {
        fixture_material(r);
        r.set_u16(ENTRY, 0x2800);
        r.set_u16(SCROLL, 1);
        r.set_u16(UV, 0x01ff);
        r.set_u16(UV + 6, 0xffff);
        material(r, PACKET, SECTION, 0, 0, None);
        assert_eq!(r.u16(PACKET.uv(0)), 0x0200);
        assert_eq!(r.u16(PACKET.uv(3)), 0);
        r.set_u16(ENTRY, 0x2000);
        // Alias the last UV with the bitmap fields of the destination.
        r.set_u32(SECTION + 8, PACKET.0 + packet::PIXELS - 6);
        for map in [None, Some(&[1, 2, 3, 4, 5, 6, 7, 8])] {
            r.set_u16(PACKET.0 + packet::PIXELS, 0x3333);
            material(r, PACKET, SECTION, 0, 0, map);
            assert_eq!(
                r.u16(PACKET.uv(3)),
                if map.is_some() { 0x3333 } else { 0x5678 }
            );
        }
    });
}

#[test]
fn dynamic_lights_wrap_rows_and_columns_independently() {
    fixture(BASE, 0x80000, |r| {
        fixture_material(r);
        r.set_u16(ENTRY, 0xe000);
        material(r, PACKET, SECTION, 0, 255, None);
        assert_eq!(
            [0, 1, 2, 3].map(|i| r.u8(PACKET.colour(i))),
            [255, 240, 0, 15]
        );
        for kind in 0..8 {
            r.set_u16(ENTRY, 0xc000 | kind);
            material(r, PACKET, SECTION, 0, 255, None);
            let expected = match kind {
                0 => [255, 240, 15],
                1 => [240, 0, 15],
                3 => [255, 240, 0],
                _ => [255, 0, 15],
            };
            assert_eq!([0, 1, 2].map(|i| r.u8(PACKET.colour(i))), expected);
        }
    });
}

#[test]
fn invisible_sections_keep_their_owner_and_malformed_streams_stop_before_the_uvs() {
    use crate::{
        contacts::store_basis,
        terrain::{GRID, SECTIONS, sections::ROW_COUNT},
    };
    struct Limit(usize);
    impl Screen for Limit {
        fn begin(&mut self, _: u32, _: u32, _: u32) {}
        fn section(&mut self, _: u32, _: u32, _: u32) {}
        fn room(&mut self, _: Records<'_>) -> bool {
            self.0 += 1;
            false
        }
        fn face(&mut self, _: Packet, _: [u32; 4], _: bool) {
            unreachable!()
        }
    }
    fixture(0x480000, 0xb0000, |r| {
        let grid = BASE + 0x1000;
        let table = BASE + 0x1800;
        let camera = BASE + 0x2000;
        let points = BASE + 0x6000;
        let directory = BASE + 0x3000;
        r.set_u32(GRID, grid);
        r.set_u32(SECTIONS, directory);
        r.set_u32(VIEW, camera);
        r.set_u32(level::POINTS, points);
        r.set_u32(grid + 4, TILES);
        r.set_u32(directory, SECTION);
        r.set_u32(camera + 124, 2 << 17);
        r.set_u32(camera + 132, (-1i32 << 17) as u32);
        let unit = [[65536, 0, 0], [0, 65536, 0], [0, 0, 65536]];
        store_basis(r, camera + 40, unit);
        for i in 0..21 {
            r.set_u16(SECTION + 0x374 + 4 * i, i16::MAX as u16);
        }
        let mut basis = [[0; 3]; 3];
        prepare(r, 0, 0, table, 0, |_| unreachable!(), |v| basis = v);
        let center = entry(table, 2, 2);
        assert_eq!(r.u32(center), 0xffff);
        assert_eq!(vector(r, center + 8), [0, 0, 3 << 17]);
        r.set_u32(camera + 132, 100 << 17);
        prepare(r, 0, 0, table, 427, |_| unreachable!(), |v| basis = v);
        assert_eq!(r.u32(center), 0);
        assert_eq!(r.u32(center + 4), SECTION);
        assert_eq!(vector(r, center + 8), [0, 0, 3 << 17]);
        r.set_u32(center, 0x8000);
        r.set_u16(SECTION + ROW_COUNT, 2);
        r.set_u32(SECTION + 8, SECTION + SECTION_HEADER + 8);
        let mut limit = Limit(0);
        draw(r, &mut limit, 0, 0, table, &basis, 0);
        assert_eq!(limit.0, 2);
        // A copy may borrow UVs at an unrelated address. Its own
        // directory and command count still govern the walk.
        r.set_u32(SECTION + 8, BASE);
        draw(r, &mut limit, 0, 0, table, &basis, 0);
        assert_eq!(limit.0, 4);
    });
}
