use super::*;
use crate::records::fixture;
use core::cell::{Cell, RefCell};
use std::io::Read;

const BGR: [u8; 27] = [
    255, 0, 0, 0, 4, 0, 0, 0, 0, 1, 2, 3, 0, 0, 255, 0, 255, 0, 255, 255, 255, 4, 5, 6, 11, 12, 13,
];
const PACKED: [u8; 19] = [
    31, 0, 0, 128, 0, 0, 1, 2, 0, 124, 224, 3, 255, 255, 3, 4, 11, 12, 13,
];

struct File<'a>(&'a [u8]);
impl Reader for File<'_> {
    fn read(&mut self, out: &mut [u8]) -> bool {
        self.0.read_exact(out).is_ok()
    }
    fn remaining(&mut self) -> Option<u64> {
        Some(self.0.len() as u64)
    }
}
fn member(bits: u8, payload: &[u8]) -> Vec<u8> {
    let mut bytes = Vec::from([0; ORIGIN]);
    bytes[..2].copy_from_slice(b"BM");
    bytes[2..6].copy_from_slice(&((ORIGIN + payload.len()) as u32).to_le_bytes());
    bytes[10] = 54;
    bytes[14] = 40;
    bytes[18] = 3;
    bytes[22] = 2;
    bytes[26] = 1;
    bytes[28] = bits;
    bytes.extend_from_slice(payload);
    bytes
}

#[test]
fn first_dot_and_lowercase_suffix_select_single_images() {
    for name in [b"one.bmp".as_slice(), b".bmp", b"data\\map.bmp"] {
        assert!(bitmap_path(name));
    }
    for name in [
        b"one.BMP".as_slice(),
        b"one",
        b"one.v2.bmp",
        b"../one.bmp",
        b"one.bmp2",
    ] {
        assert!(!bitmap_path(name));
    }
}

#[test]
fn every_bgr_and_rgb555_source_colour() {
    for red in 0..=255u8 {
        for green in 0..=255u8 {
            for blue in 0..=255u8 {
                let [r, g, b] = [red, green, blue].map(u16::from);
                assert_eq!(
                    bgr(blue, green, red, false),
                    (r / 8) * 1024 + (g / 8) * 32 + b / 8
                );
                assert_eq!(
                    bgr(blue, green, red, true),
                    (r / 8) * 2048 + (g / 4) * 32 + b / 8
                );
            }
        }
    }
    for p in 0..=65535 {
        assert_eq!(
            promote(p),
            (p / 1024 % 32) * 2048 + (p / 32 % 32) * 64 + p % 32
        );
    }
}

#[test]
fn packed_and_bgr_rows_consume_the_trailer_and_keep_destination_padding() {
    let mut data = Vec::new();
    for _ in 0..2 {
        data.extend(member(24, &BGR));
        data.extend(member(16, &PACKED));
    }
    data.extend(member(8, &PACKED[..11]));
    let mut file = File(&data);
    fixture(0x400000, 0x10000, |r| {
        let dst = Surface {
            base: 0x400011,
            layout: Layout {
                width: 3,
                height: 2,
                pitch: 10,
            },
        };
        for (bits, wide, want) in [
            (24, true, [0xf800, 0x07e0, 0xffff, 31, 32, 0]),
            (16, true, [0xf800, 0x07c0, 0xffdf, 31, 0, 0]),
            (24, false, [0x7c00, 0x03e0, 0x7fff, 31, 0, 0]),
            (16, false, [0x7c00, 0x03e0, 0xffff, 31, 0x8000, 0]),
            (8, true, [0xcdcd; 6]),
        ] {
            r.write_bytes(dst.base, &[0xcd; 20]);
            let h = Member::header(&mut file).unwrap();
            assert_eq!(h.bits, bits);
            assert!(h.decode(r, &mut file, dst, wide));
            for y in 0..2 {
                for x in 0..3 {
                    assert_eq!(r.u16(dst.row(y) + 2 * x), want[(3 * y + x) as usize]);
                }
                assert_eq!(r.u32(dst.row(y) + 6), 0xcdcdcdcd);
            }
        }
        assert!(file.0.is_empty());
    });
}

#[test]
fn invalid_offsets_storage_and_short_last_rows_do_not_run_into_the_next_file() {
    let data = member(24, &BGR);
    for i in 10..14 {
        let mut bad = data.clone();
        bad[i] += 1;
        assert!(Member::header(&mut File(&bad)).is_none());
    }
    for i in 0..ORIGIN {
        assert!(Member::header(&mut File(&data[..i])).is_none());
    }
    for i in 0..BGR.len() {
        let mut bad = data.clone();
        bad[2] = (ORIGIN + i.min(23)) as u8;
        assert!(Member::header(&mut File(&bad)).is_none());
    }
    fixture(0x400000, 0x10000, |r| {
        for i in 0..BGR.len() {
            let mut file = File(&data[..ORIGIN + i]);
            let mut h = Member::header(&mut file).unwrap();
            let mut dst = Surface {
                base: 0x400001,
                layout: h.layout,
            };
            h.compression = 1;
            assert!(!h.decode(r, &mut file, dst, true));
            assert_eq!(file.0.len(), i);
            h.compression = 0;
            dst.layout.pitch = 5;
            assert!(!h.decode(r, &mut file, dst, true));
            assert_eq!(file.0.len(), i);
            dst.layout.pitch = 8;
            assert!(!h.decode(r, &mut file, dst, true));
            assert!(file.0.is_empty());
        }
    });
    let big = member(24, &[0; 3147]);
    let mut f = File(&big);
    let h = Member::header(&mut f).unwrap();
    assert_eq!(h.trailer, 3123);
    assert!(f.skip(0) && f.skip(3147));
    assert!(f.0.is_empty());
    assert!(!File(&big).skip(u32::MAX));
    let mut bad = data.clone();
    for low in 0..=65535 {
        for high in [0u32, 0x7fff0000, 0x80000000, 0xffff0000] {
            let w = high + low;
            bad[18..22].copy_from_slice(&w.to_le_bytes());
            bad[2..6].copy_from_slice(&0xdeadbeefu32.to_le_bytes());
            let h = Member::header(&mut File(&bad));
            if (1..=8192).contains(&w) {
                let h = h.unwrap();
                assert_eq!(h.row, 3 * w);
                assert_eq!(h.pad, 4 * (3 * w).div_ceil(4) - 3 * w);
                assert_eq!(h.trailer + 54 + 2 * (h.row + h.pad), 0xdeadbeef);
            } else {
                assert!(h.is_none());
            }
        }
    }
}

#[derive(Default)]
struct Heap {
    fail: u32,
    calls: Cell<u32>,
    freed: RefCell<Vec<u32>>,
}
impl Storage for Heap {
    fn allocate(&self, bytes: u32) -> u32 {
        assert!(bytes <= 256);
        let n = self.calls.get() + 1;
        self.calls.set(n);
        if self.fail == n {
            0
        } else {
            0x520000 + 256 * n
        }
    }
    fn release(&self, base: u32) {
        self.freed.borrow_mut().push((base - 0x520000) / 256);
    }
}

#[test]
fn one_based_lists_release_all_completed_members_on_every_failure() {
    let mut data = Vec::from(2u32.to_le_bytes());
    data.extend(member(24, &BGR));
    data.extend(member(16, &PACKED));
    fixture(0x500000, 0x30000, |r| {
        r.set_u8(RGB565, 1);
        for (fail, order) in [
            (1, &[][..]),
            (2, &[1]),
            (3, &[2, 1]),
            (4, &[3, 2, 1]),
            (5, &[3, 4, 2, 1]),
            (6, &[5, 3, 4, 2, 1]),
            (0, &[3, 4, 5, 6, 2, 1]),
        ] {
            let heap = Heap {
                fail,
                ..Default::default()
            };
            let list = load_list(r, &mut File(&data), &heap);
            if fail != 0 {
                assert_eq!(list, 0);
            } else {
                assert_eq!(at(r, list, 0), Some(0));
                assert_eq!(at(r, list, 3), None);
                assert_eq!(at(r, list, 1), Some(0x520400));
                let second = surface(r, at(r, list, 2).unwrap()).unwrap();
                assert_eq!(second.base, 0x520500);
                assert_eq!(r.u16(second.base), 0xf800);
                free_list(r, list, &heap);
            }
            assert_eq!(heap.freed.into_inner(), order);
        }
        let heap = Heap::default();
        assert_eq!(load_list(r, &mut File(&data[..data.len() - 1]), &heap), 0);
        assert_eq!(heap.freed.into_inner(), [5, 3, 4, 2, 1]);
        for n in [3u32, u32::MAX / 4, u32::MAX] {
            data[..4].copy_from_slice(&n.to_le_bytes());
            let heap = Heap::default();
            assert_eq!(load_list(r, &mut File(&data), &heap), 0);
            assert_eq!(heap.calls.get(), 0);
        }
    });
}
