use super::*;
use crate::records::fixture;
use core::cell::{Cell, RefCell};

const BASE: u32 = 0x4a0000;
const ITEM: u32 = BASE + 128;
const CHUNK: u32 = ITEM + 48;
const BODY: u32 = CHUNK + HEADER;
const BUFFER: u32 = BASE + 0x10000;

fn prepare(r: Records<'_>, bytes: u32) {
    r.set_u32(ITEM, CHUNK);
    r.set_u32(ITEM + 32, bytes);
    r.set_u32(CHUNK, u32::from_be_bytes(*b"GRDB"));
    r.set_u32(CHUNK + 4, bytes);
    r.set_u32(BODY + 4, 3);
    r.set_u32(BODY + 8, 3);
    r.set_u32(BODY + 24, 1);
}

#[test]
fn validate_the_last_grid_before_publishing_or_allocating() {
    fixture(BASE, 65536, |r| {
        let rejected = |error| {
            assert_eq!(
                install(r, ITEM, |_| unreachable!(), |_| unreachable!()),
                Err(error)
            );
            assert_eq!(r.u32(GRID), 0);
            assert_eq!(r.u32(DESCRIPTOR), 0);
            assert_eq!(r.u32(BODY + 12), 19);
        };
        r.set_u32(BODY + 12, 19);
        for span in 0..68 {
            prepare(r, span);
            rejected(match span {
                0 => GridError::Missing,
                1..8 => GridError::Chunks,
                _ => GridError::Dimensions,
            });
        }
        prepare(r, 68);
        assert!(Plan::read(r, ITEM).is_ok());
        r.set_u32(CHUNK + 4, 0);
        rejected(GridError::Chunks);
        r.set_u32(CHUNK + 4, u32::MAX);
        rejected(GridError::Chunks);
        prepare(r, 68);
        r.set_u32(BODY + 8, u32::MAX);
        rejected(GridError::Dimensions);
        for slot in 0..5 {
            prepare(r, 68);
            r.set_u32(BODY + 36 + 4 * slot, 4 * SECTION_COUNT);
            if slot == 2 {
                // A sentinel is never interpreted as a directory index.
                assert!(Plan::read(r, ITEM).is_ok());
            } else {
                rejected(GridError::Section);
            }
            r.set_u32(BODY + 36 + 4 * slot, 0);
        }
        prepare(r, 68);
        r.set_u32(ITEM + 32, 76);
        r.set_u32(CHUNK + 68 + 4, 8);
        assert!(Plan::read(r, ITEM).is_ok());
        r.set_u32(CHUNK + 68, u32::from_be_bytes(*b"GRDB"));
        rejected(GridError::Dimensions);
    });
}

#[test]
fn allocation_failure_returns_only_the_new_indices_and_keeps_the_old_map() {
    fixture(BASE, 65536, |r| {
        prepare(r, 68);
        r.set_u32(GRID, 7);
        r.set_u32(DESCRIPTOR, 9);
        r.set_u32(BODY + 12, 22);
        for failed in 0..3 {
            let at = Cell::new(0);
            let held = RefCell::new(Vec::new());
            let allocate = |size| {
                let i = at.get();
                assert_eq!(size, [64, 16, 32][i]);
                at.set(i + 1);
                if i == failed { 0 } else { 51 + i as u32 }
            };
            let result = install(r, ITEM, allocate, |key| held.borrow_mut().push(key));
            assert_eq!(result, Err(GridError::Storage));
            assert_eq!(held.take(), [51, 52][..failed]);
            assert_eq!((r.u32(GRID), r.u32(DESCRIPTOR)), (7, 9));
            assert_eq!(r.u32(BODY + 12), 22);
        }
    });
}

#[test]
fn scratch_uses_recorded_sizes_and_release_reads_links_as_it_goes() {
    fixture(BASE, 0x80000, |r| {
        let index = Cell::new(0);
        let allocate = |size| {
            let i = index.get();
            let key = BUFFER + i * 8192;
            index.set(i + 1);
            r.set_u32(key - 4, size + 4);
            r.set_u32(key + size, u32::MAX);
            r.set_u8(key + size + 4, 9);
            key
        };
        begin(r, allocate);
        for (field, size) in [(SECTIONS, 416), (POINTS, 6936)] {
            let key = r.u32(field);
            assert_eq!(r.u32(key + size), 0);
            assert_eq!(r.u8(key + size + 4), 9);
        }
        assert_eq!(index.get(), 5);
        let released = RefCell::new(Vec::new());
        end(r, |key| {
            released.borrow_mut().push(key);
            if key == BUFFER {
                r.set_u32(SHEETS + 4, 81);
            }
        });
        assert_eq!(
            released.take(),
            [
                BUFFER,
                BUFFER + 8192,
                81,
                BUFFER + 16384,
                BUFFER + 24576,
                BUFFER + 32768
            ]
        );
    });
}
