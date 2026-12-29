use super::*;
use crate::{records::fixture, render::RGB565};

#[test]
fn the_last_pixel_format_selects_the_source_and_relocates_the_header() {
    const BASE: u32 = 0x500000;
    const ASSET: u32 = 0x520001;
    const BANK: u32 = 0x560007;
    fixture(BASE, 0x80000, |r| {
        let mut next = ASSET;
        let mut push = |tag: [u8; 4], size: u32| {
            let at = next;
            r.set_u32(at, u32::from_be_bytes(tag));
            r.set_u32(at + 4, size);
            next += size;
            at + 8
        };
        let ccb = push(*b"CCB ", 76) + 4;
        let original = push(*b"PX16", 8 + 2 * PIXELS as u32);
        r.set_u16(original, 1);
        let indexed = push(*b"PDAT", 8 + PIXELS as u32);
        r.set_u8(indexed, 35);
        r.set_u8(indexed + 65535, 71);
        let plut = push(*b"PLUT", 532) + 12;
        r.set_u16(plut + 2, 0xffff);
        r.set_u8(RGB565, 1);
        assert!(install(r, 4, BANK, ASSET, next - ASSET).is_none());
        assert_eq!(r.u32(level::SHEETS + 16), BANK);
        assert_eq!(r.u32(ccb + 40), indexed);
        assert_eq!(r.u32(ccb + 44), plut - 8);
        assert_eq!(r.u32(BANK + 40), BANK + 64);
        assert_eq!(r.u8(BANK + 64), 35);
        assert_eq!(r.u8(BANK + 64 + 65535), 71);
        let palette = BANK + 64 + 65536;
        assert_eq!(r.u32(BANK + 48), palette);
        assert_eq!(r.u32(BANK + 44), palette + 32 * 512);
        assert_eq!(r.u16(palette + 2), 32);
        assert_eq!(r.u16(palette + 32 * 512 + 2), 0xffe0 | 31);
    });
}

#[test]
fn the_page_requires_full_coverage_and_neutral_row_identity() {
    const ASSET: u32 = 0x13000000;
    const ADDRESS: u32 = 0x14000000;
    let ccb = 12;
    let pixels = 84;
    let palette = pixels + 2 * PIXELS + 20;
    let mut image = vec![0; BANK];
    let mut data = vec![0; palette + ROW];
    let put =
        |bytes: &mut [u8], i: usize, v: u32| bytes[i..i + 4].copy_from_slice(&v.to_le_bytes());
    put(&mut data, 0, u32::from_be_bytes(*b"CCB "));
    put(&mut data, 4, 76);
    put(&mut data, ccb + 40, ASSET + pixels as u32);
    put(&mut data, ccb + 44, ASSET + palette as u32 - 8);
    put(&mut data, pixels - 8, u32::from_be_bytes(*b"PX16"));
    put(&mut data, pixels - 4, 2 * PIXELS as u32 + 8);
    put(&mut data, pixels, 0xffff);
    put(&mut data, palette - 20, u32::from_be_bytes(*b"PLUT"));
    put(&mut data, palette - 16, 532);
    put(&mut image, 36, 7 << 16);
    put(&mut image, 40, ADDRESS + 64);
    put(&mut image, 44, ADDRESS + 64 + 65536 + 32 * 512);
    put(&mut image, 48, ADDRESS + 64 + 65536);
    let u = Upload {
        slot: 0,
        bank: ADDRESS,
        asset: ASSET,
        size: data.len() as u32,
        descriptor: ASSET + 12,
    };
    let mut store = Atlas::new();
    assert!(store.forget(0));
    store.capture(u, &image, &data);
    let page = store.pages()[0];
    assert_ne!(page.serial, 0);
    let (indices, colours) = image[HEADER..].split_at(PIXELS);
    let (serial, source) = store.original(0, ADDRESS + 64, indices, colours).unwrap();
    assert_eq!(serial, page.serial);
    assert_eq!(source[0], 0xffff);
    assert_eq!(source.as_ptr(), page.source);
    store.enable(false);
    assert_eq!(store.pages()[0].serial, 0);
    assert!(!store.forget(0));
    store.enable(true);
    image[BANK - 1] = 1;
    store.capture(u, &image, &data);
    assert_eq!(store.pages()[0].serial, 0);
}
