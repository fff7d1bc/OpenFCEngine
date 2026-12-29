use super::*;
use crate::records::fixture;

const BASE: u32 = 0x4a0000;
const ITEM: u32 = BASE + 128;
const DATA: u32 = ITEM + 64;

fn chunk(r: Records<'_>, key: u32, kind: [u8; 4], bytes: u32, id: u32) -> Span {
    let tag = u32::from_le_bytes(kind);
    r.set_u32(key, tag);
    r.set_u32(key + 4, bytes);
    r.set_u32(key + 8, id);
    Span {
        key,
        span: bytes,
        tag,
    }
}

fn banks(r: Records<'_>) {
    for (i, field) in BANKS.into_iter().enumerate() {
        r.set_u32(field, BASE + 0x8000 + i as u32 * BANK_BYTES);
    }
}

#[test]
fn the_current_model_owns_both_the_reference_and_its_frames() {
    fixture(BASE, 65536, |r| {
        banks(r);
        let mut tables = geometry::Tables::new();
        let table = DATA;
        let block = DATA + 32;
        let make_table = || {
            let span = chunk(r, table, *b"FRD3", 24, 255);
            r.set_u32(table + 12, u32::from_le_bytes(*b"LVD4"));
            r.set_u32(table + 16, 1);
            r.set_u32(table + 20, 7);
            r.set_u32(ITEM, 255);
            span
        };
        tables.remember(r, make_table()).unwrap();
        tables
            .remember(r, chunk(r, block, *b"LVD4", 16, 7))
            .unwrap();
        tables.bind(r, ITEM, 1, false).unwrap();
        assert_eq!(r.u32(ITEM), table + 16);
        assert_eq!(r.u32(table + 20), block + 12);

        let mut next = geometry::Tables::new();
        next.remember(r, make_table()).unwrap();
        next.remember(r, chunk(r, block, *b"LND4", 16, 7)).unwrap();
        assert_eq!(next.bind(r, ITEM, 1, false), Err(Error::Table));
        assert_eq!(
            next.remember(r, chunk(r, block, *b"LVD4", 16, 256)),
            Err(Error::Bank)
        );
        r.set_u32(block + 12, 1);
        assert_eq!(
            next.remember(r, chunk(r, block, *b"LVD4", 16, 7)),
            Err(Error::Geometry)
        );
        r.set_u32(table + 16, u32::MAX);
        assert_eq!(
            next.remember(r, chunk(r, table, *b"FRD3", 24, 255)),
            Err(Error::References)
        );
    });
}

#[test]
fn skipped_records_and_optional_parts_keep_their_distinct_offsets() {
    fixture(BASE, 65536, |r| {
        let tags = [
            *b"LVD3", *b"LAD3", *b"ATD3", *b"BBD3", *b"SHD3", *b"DmnA", *b"YHD3", *b"IMD3",
            *b"LQD3", *b"LTD3",
        ];
        r.set_u32(ITEM, DATA);
        r.set_u32(ITEM + 32, 28 * tags.len() as u32);
        for (i, tag) in tags.into_iter().enumerate() {
            chunk(r, DATA + 28 * i as u32, tag, 28, 12);
        }
        let parts = Parts::read(r, ITEM, &mut geometry::Tables::new()).unwrap();
        assert_eq!(parts.palette.unwrap().key, DATA + 28);
        assert_eq!(parts.channels.unwrap().key, DATA + 56);
        assert_eq!(parts.boxes.unwrap().key, DATA + 84);
        assert_eq!(parts.shade, DATA + 120);
        assert_eq!(parts.clips, DATA + 148);
        assert_eq!(r.u32(parts.clips), 1);
        assert_eq!(parts.hierarchy.unwrap().start, DATA + 180);
        assert_eq!(parts.poses.unwrap().start, DATA + 208);
        assert_eq!(parts.links.unwrap().start, DATA + 236);
        assert_eq!(parts.materials.unwrap().start, DATA + 264);
    });
}

#[test]
fn a_rig_uses_its_last_part_flag_and_checks_only_indexed_samples() {
    fixture(BASE, 65536, |r| {
        let parts = Parts {
            hierarchy: Some(DATA..DATA + 20),
            poses: Some(DATA + 20..DATA + 26),
            ..Parts::default()
        };
        r.set_u16(DATA + 8, u16::MAX);
        r.set_u8(DATA + 7, 0x20);
        assert_eq!(
            bind_joints(r, ITEM, &parts, 3, [0; 2]),
            Err(Error::Articulated)
        );
        r.set_u8(DATA + 7, 0x80);
        assert_eq!(
            bind_joints(r, ITEM, &parts, 3, [0; 2]),
            Err(Error::Articulated)
        );
        r.set_u8(DATA + 7, 0xa0);
        bind_joints(r, ITEM, &parts, 3, [0; 2]).unwrap();
        assert_eq!(r.u32(ITEM + HIERARCHY), DATA);
        assert_eq!(r.u32(ITEM + POSES), DATA + 20);
    });
}

#[test]
fn only_complete_material_records_advance_the_cursor() {
    fixture(BASE, 0x80000, |r| {
        for tag in 0..=u8::MAX {
            for length in 1..=16 {
                r.set_u8(DATA, tag);
                r.set_u32(DATA + 12, 0);
                let accepted = match tag {
                    0 | 1 => length % 4 == 0,
                    2 | 3 => length == 16,
                    _ => false,
                };
                assert_eq!(bind_materials(r, DATA..DATA + length).is_ok(), accepted);
            }
        }
        r.set_u8(DATA, 2);
        r.set_u32(DATA + 12, 11);
        assert_eq!(bind_materials(r, DATA..DATA + 16), Err(Error::Sheet));
        r.set_u32(SHEETS + 40, 0xcafe);
        for tag in [2, 3] {
            r.set_u8(DATA, tag);
            r.set_u32(DATA + 12, 10);
            bind_materials(r, DATA..DATA + 16).unwrap();
            assert_eq!(r.u32(DATA + 12), 0xcafe);
            assert_eq!(r.u8(DATA), if tag == 3 { 0 } else { 2 });
        }
    });
}

#[test]
fn short_or_incomplete_models_never_enter_the_catalogue() {
    fixture(BASE, 65536, |r| {
        r.set_u32(ITEM, DATA);
        r.set_u32(ITEM + descriptors::TAG, 67);
        r.set_u32(ITEM + descriptors::ID, 88);
        for span in 0..=60 {
            r.set_u32(ITEM + 32, 60);
            chunk(r, DATA, *b"IGD4", span, 0);
            let result = install(r, ITEM);
            assert!(result.is_err());
            assert_eq!(descriptors::matching(r, ITEM), 0);
        }
        let count = DATA + 128;
        chunk(r, count, *b"BBD3", 64, 1);
        let bounds = || Span {
            key: count,
            span: 64,
            tag: u32::from_le_bytes(*b"BBD3"),
        };
        assert_eq!(bind_boxes(r, ITEM, bounds(), 4), Err(Error::Boxes));
        bind_boxes(r, ITEM, bounds(), 3).unwrap();
        assert_eq!(r.u32(count + 12), 48);
    });
}

#[test]
fn articulated_ranges_fit_the_source_and_the_output() {
    fixture(BASE, 65536, |r| {
        let parts = Parts {
            hierarchy: Some(DATA..DATA + 20),
            poses: Some(DATA + 20..DATA + 26),
            ..Parts::default()
        };
        r.set_u8(DATA, 7);
        r.set_u8(DATA + 7, 0xbf);
        r.set_u8(DATA + 1, 255);
        r.set_u8(DATA + 2, 1);
        r.set_u8(DATA + 3, 10);
        r.set_u8(DATA + 4, 20);
        let bind = || bind_joints(r, ITEM, &parts, 3, [400, 30]);
        bind().unwrap();
        r.set_u8(DATA + 2, 2);
        assert_eq!(bind(), Err(Error::Articulated));
        r.set_u8(DATA + 2, 0);
        r.set_u8(DATA + 4, 21);
        assert_eq!(bind(), Err(Error::Articulated));
        r.set_u8(DATA + 4, 20);
        r.set_u8(DATA, 8);
        assert_eq!(bind(), Err(Error::Articulated));
    });
}

#[test]
fn commands_follow_the_smallest_frame_and_only_relocated_materials() {
    fixture(BASE, 0x80000, |r| {
        let model = DATA;
        let links = DATA + 128;
        let command = links + 4;
        let material = links + 20;
        r.set_u32(model + LINKS, links);
        r.set_u32(links, 1);
        r.set_u8(material, 1);
        r.set_u8(material + 4, 3);
        let materials = bind_materials(r, material..material + 20).unwrap();
        // Relocating texture kind 3 turns its first byte into zero.
        assert_eq!(r.u8(material + 4), 0);
        let blocks = DATA + 320;
        for (i, field) in [VERTICES, NORMALS, RADII].into_iter().enumerate() {
            let table = DATA + 192 + 16 * i as u32;
            r.set_u32(model + field, table);
            r.set_u32(table, 2);
            r.set_u32(table + 4, blocks);
            r.set_u32(table + 8, blocks + 64);
        }
        r.set_u32(blocks, 5);
        r.set_u32(blocks + 64, 4);
        let accepted = |word| {
            r.set_u32(command, word);
            command::check(r, model, 2, true, &materials).is_ok()
        };
        r.set_u8(command + 7, 3);
        r.set_u8(command + 11, 3);
        assert!(accepted(0x0004_04c4)); // Four vertex colours.
        assert!(!accepted(0x0004_04c5)); // A fifth reads into the next command.
        assert!(!accepted(0x0000_04c4)); // Not a relocated texture.
        assert!(!accepted(0x0005_04c4));
        assert!(!accepted(0xffff_0414)); // RGB beyond the last byte.
        for index in [7, 11] {
            r.set_u8(command + index, 4);
            assert!(!accepted(0x0004_04c4));
            r.set_u8(command + index, 3);
        }
        r.set_u8(command + 7, 4);
        assert!(!accepted(0x0004_0684)); // Both rectangle radii count.
        assert!(accepted(0x0004_0584)); // A square uses the first radius.
        assert!(accepted(0x000c_8804)); // A fan uses a cap, no texture.
        r.set_u8(command + 8, 4);
        assert!(!accepted(0x000c_8804));
        assert!(accepted(0xffff_0fff)); // Unknown shape, never emitted.
    });
}

#[test]
fn flat_reflections_can_borrow_only_the_adjacent_radii_header() {
    fixture(BASE, 65536, |r| {
        let model = DATA;
        let links = DATA + 128;
        let command = links + 4;
        let normals = DATA + 224;
        let radii = normals + 16;
        chunk(r, normals - 12, *b"LND4", 16, 1);
        chunk(r, radii - 12, *b"LRD3", 16, 1);
        let points = DATA + 256;
        r.set_u32(points, 3);
        for (i, (field, block)) in [(VERTICES, points), (NORMALS, normals), (RADII, radii)]
            .into_iter()
            .enumerate()
        {
            let table = DATA + 160 + 8 * i as u32;
            r.set_u32(model + field, table);
            r.set_u32(table, 1);
            r.set_u32(table + 4, block);
        }
        r.set_u32(model + LINKS, links);
        r.set_u32(links, 1);
        let materials = command::Materials::new(4);
        let valid = |word, rigid| {
            r.set_u32(command, word);
            command::check(r, model, 1, rigid, &materials).is_ok()
        };
        assert!(valid(0x8303, true));
        assert!(!valid(0x8303, false));
        assert!(!valid(0x8323, true));
        r.set_u8(command + 8, 1);
        assert!(!valid(0x8303, true));
        r.set_u8(command + 8, 0);
        r.set_u32(radii - 8, 20);
        assert!(!valid(0x8303, true));
        assert!(valid(0x0303, true));
    });
}
