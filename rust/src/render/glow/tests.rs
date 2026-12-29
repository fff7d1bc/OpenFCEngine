use super::*;
use crate::records::fixture;

const START: u32 = 0x500000;

fn fan() -> Glow {
    Glow {
        star: false,
        primary: 0xabcdef77,
        secondary: 0x12345678,
        cap: 4,
        size: 64,
        bias: 512,
        phase: 0,
    }
}

#[test]
fn rejection_precedes_reservation_and_a_zero_cap_still_writes_one_command() {
    fixture(0x480000, 0xa0000, |r| {
        let mut glow = fan();
        glow.cap = 0;
        r.set_u32(packet::CURSOR, START);
        r.set_u32(START + packet::XY + 4, 0xdeadbeef);
        glow.draw(r, [42, -9, 512]);
        assert_eq!(r.u32(packet::CURSOR), START);
        glow.draw(r, [42, -9, 513]);
        assert_eq!(r.u32(packet::CURSOR), START + packet::BYTES);
        assert_eq!(r.u32(START), 1);
        assert_eq!(r.u32(START + packet::COLOUR), 0xabcdef00);
        assert_eq!(r.u32(START + packet::XY), 0xfff7002a);
        assert_eq!(r.u32(START + packet::XY + 4), 0xdeadbeef);
    });
}

#[test]
fn a_cap_between_quadrants_leaves_gaps_in_the_rim() {
    fixture(0x480000, 0xa0000, |r| {
        let mut glow = fan();
        glow.cap = 7;
        r.set_u32(packet::CURSOR, START);
        for i in 0..7 {
            r.set_u32(Packet(START + packet::BYTES * i).xy(1), 0xdeadbeef);
        }
        // Zero trig table. Each ray falls on the same center.
        glow.draw(r, [8, -1, 4096]);
        for i in 0..7 {
            let expected = if matches!(i, 0 | 1 | 3 | 5) {
                0xffff0008
            } else {
                0xdeadbeef
            };
            assert_eq!(r.u32(Packet(START + packet::BYTES * i).xy(1)), expected);
        }
        assert_eq!(r.u32(packet::CURSOR), START + 7 * packet::BYTES);
    });
}

#[test]
fn a_star_uses_a_masked_inner_shift_and_opposite_inner_windings() {
    fixture(0x480000, 0xa0000, |r| {
        let mut glow = fan();
        glow.star = true;
        glow.phase = 33;
        r.set_u32(packet::CURSOR, START);
        r.set_u16(0x48b8c8 + 2048, 32768);
        glow.draw(r, [40, 0, 4096]);
        let first = Packet(START);
        let next = Packet(START + packet::BYTES);
        assert_eq!(r.u32(first.colour(0)), 0x12345600);
        assert_eq!(r.u32(first.colour(1)), 0xabcdef77);
        assert_eq!(r.u32(first.xy(0)), (64 << 16) + 40);
        assert_eq!(r.u32(first.xy(1)), 8);
        assert_eq!(r.u32(first.xy(2)), 72);
        assert_eq!(r.u32(next.xy(1)), (32 << 16) + 40);
        assert_eq!(r.u32(next.xy(2)), 0xffe00028);
    });
}
