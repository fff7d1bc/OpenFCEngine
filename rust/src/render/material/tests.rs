use super::*;
use crate::records::fixture;

const BASE: u32 = 0x4a0000;
const DEST: Packet = Packet(BASE + 0x200);
const MAT: u32 = BASE + 0x300;
const IMAGE: u32 = BASE + 0x400;

#[test]
fn every_surface_mode_preserves_texture_and_corner_bits() {
    for command in 0..=u8::MAX {
        let shade = Shade::from_command(command);
        for tinted in [false, true] {
            let code = shade.surface_command(command, tinted);
            let mode = (command >> 4) & 7;
            let expected = match mode {
                0 | 2 if tinted => 3,
                0 => 2,
                1 | 6 => 3,
                4 if tinted => 5,
                other => other,
            };
            assert_eq!(code & 0x87, command & 0x87);
            assert_eq!(code & 8 != 0, command & 8 != 0 || mode == 6);
            assert_eq!((code >> 4) & 7, expected);
        }
    }
}

fn sheet(r: Records<'_>) {
    r.set_u32(MAT + 12, IMAGE);
    r.set_u32(IMAGE + 36, 0x0007_00fa);
    r.set_u32(IMAGE + 40, 0x2222_1111);
    r.set_u32(IMAGE + 48, 0x1004);
    for i in 0..4 {
        r.set_u16(MAT + 4 + 2 * i, 6 + i as u16);
    }
}

#[test]
fn shifted_pairs_read_the_shift_live_even_when_the_first_write_changes_it() {
    fixture(BASE, 65536, |r| {
        sheet(r);
        let packet = Packet(UV_SHIFT - packet::UV);
        r.set_u16(UV_SHIFT, 1);
        texture(r, packet, MAT, 0xb4, Source::Mesh);
        assert_eq!([0, 1, 2, 3].map(|i| r.u16(packet.uv(i))), [7, 14, 15, 16]);
        assert_eq!(r.u32(packet.0 + packet::PALETTE), 0x5004);
        assert_eq!(r.u32(packet.0 + packet::PIXELS), 0x2222_1111);
        assert_eq!(r.u8(packet.0 + packet::FORMAT), 7);
        assert_eq!(r.u8(packet.0 + packet::SLOT), 250);
    });
}

#[test]
fn fragment_uses_one_normal_the_original_command_and_the_base_palette() {
    fixture(BASE, 0x80000, |r| {
        sheet(r);
        let points = [[1, 2, 1], [3, 4, -1], [5, 6, -3], [7, 8, 7], [4096, 0, 0]];
        r.set_u32(packet::CURSOR, DEST.0);
        r.set_u32(DEST.colour(1), 0xaa55aa55);
        r.set_u32(MAT, 0x20_fe_f0);
        r.set_u32(LIGHT, 65536);
        assert!(!fragment(r, 2, 0xd3, MAT, &points));
        assert!(fragment(r, 3, 0xd3, MAT, &points));
        assert_eq!(r.u32(packet::CURSOR), DEST.0 + packet::BYTES);
        assert_eq!(r.u32(DEST.0) as i32, -257);
        assert_eq!(r.u32(DEST.colour(0)), 0x40ffff);
        assert_eq!(r.u32(DEST.colour(1)), 0xaa55aa55);
        assert_eq!(r.u8(DEST.0 + packet::COMMAND), 0xd3);
        assert_eq!(r.u32(DEST.0 + packet::PALETTE), 0x1004);
        assert_eq!(r.u16(DEST.uv(3)), 9);
    });
}

#[test]
fn vertex_tint_reloads_the_material_from_the_previous_colour_write() {
    fixture(BASE, 65536, |r| {
        let command = BASE + 128;
        let normal = BASE + 160;
        r.set_u32(command, 0x43);
        r.set_u16(normal, 4096);
        r.set_u32(LIGHT, 65536);
        r.set_u32(DEST.colour(2), 0x1234_4422);
        surface(r, command, DEST, DEST.colour(2), normal, true);
        assert_eq!(r.u32(DEST.colour(2)), 0x3232_6422);
        assert_eq!(r.u32(DEST.colour(1)), 0x4242_8400);
        assert_eq!(r.u32(DEST.colour(0)), 0x4242_8400);
        assert_eq!(r.u8(DEST.0 + packet::COMMAND), 0x53);
    });
}
