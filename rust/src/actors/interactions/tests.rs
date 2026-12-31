use super::*;
use crate::{
    actors::{CLOCK, HEAD},
    contacts::store_vector,
    records::fixture,
};

const A: u32 = 0x490000;
const B: u32 = A + 512;
const C: u32 = B + 512;
const DEF: u32 = C + 512;

#[test]
fn signed_extents_round_toward_zero_and_carriers_bind_once() {
    fixture(0x480000, 0xa0000, |r| {
        let body = Actor::at(A).unwrap();
        assert_eq!(trigger::BYTES, 184);
        r.set_u8(A + 22, 38);
        r.set_u32(HEAD, B);
        r.set_u32(B + 8, 0x40000007);
        r.set_u16(B + 20, 7);
        store_vector(r, B + 80, [-100, 200, 300]);
        r.set_u16(DEF + 44, 7);
        r.set_u16(DEF + 48, (-25i16) as u16);
        r.set_u16(DEF + 50, 31);
        r.set_u16(DEF + 52, 25);
        trigger::initialize(r, body, DEF, |_, _| 20);
        assert_eq!([178, 180, 182].map(|i| signed(r, A + i)), [15, 12, -12]);
        assert_eq!((r.u32(A + 104), r.u16(A + 110)), (256, 16));
        assert_eq!(r.u8(A + 176), 255);
        let tick = || trigger::tick(r, body, || panic!(), |_, _| panic!());
        tick();
        assert_eq!((r.u32(A + 168), r.u32(A + 172)), (B, 0x40000007));
        assert_eq!(vector(r, A + 92), [-100, 200, 300]);
        r.set_u32(B + 8, 7);
        r.set_u32(B + 80, 999);
        tick();
        assert_eq!(r.u32(A + 172), u32::MAX - 2);
        r.set_u32(B + 8, 0x40000007);
        tick();
        assert_eq!(vector(r, A + 80), [-100, 200, 300]);
    });
}

#[test]
fn once_per_tick_and_disabled_are_independent_of_entrant_rotation() {
    fixture(0x480000, 0xa0000, |r| {
        let body = Actor::at(A).unwrap();
        let other = Actor::at(B).unwrap();
        r.set_u8(A + 22, 14);
        r.set_u8(A + 161, 1);
        r.set_u16(A + 162, 1);
        r.set_u8(B + 22, 1);
        for flags in 0..=u8::MAX {
            r.set_u8(A + 160, flags);
            r.set_u32(CLOCK, 0);
            assert_eq!(trigger::accepts(r, body, other), flags & 20 == 0);
            r.set_u32(CLOCK, 1);
            assert_eq!(trigger::accepts(r, body, other), flags & 16 == 0);
        }
        r.set_u8(A + 160, 0);
        r.set_u8(A + 22, 38);
        r.set_u16(A + 110, 8);
        r.set_u16(A + 178, 1);
        r.set_u16(A + 180, 2);
        r.set_u16(A + 182, 4);
        store_vector(r, B + 92, [64, 0, 0]);
        other.shape().set_basis(r, world_axes(r, 0, 0, 0));
        assert!(!trigger::accepts(r, body, other));
        other
            .shape()
            .set_basis(r, [[0, 0, -65536], [0, 65536, 0], [65536, 0, 0]]);
        assert!(trigger::accepts(r, body, other));
    });
}

#[test]
fn redirect_precedes_retirement_and_the_script_uses_the_updated_number() {
    fixture(0x480000, 0xa0000, |r| {
        let body = Actor::at(A).unwrap();
        let shot = Actor::at(B).unwrap();
        r.set_u32(CLOCK, 76);
        r.set_u32(A + 8, 0x40000007);
        r.set_u8(A + 160, 9);
        r.set_u32(B + 200, C);
        r.set_u32(C + 8, 0x10013);
        r.set_u32(B + 192, 0xbeef);
        r.set_u32(B + 132, 5);
        store_vector(r, B + 120, [-3, 2, -1]);
        trigger::contact(
            r,
            body,
            shot,
            |retiring| {
                assert_eq!(retiring.key(), B);
                assert_eq!(r.u32(A + 164), 76);
                assert_eq!(shot.flags(r), 0x04000000);
                assert_eq!(
                    [192, 196, 200, 204, 224].map(|i| r.u32(B + i)),
                    [0xbeef, C, A, 0x40000007, 1]
                );
                assert_eq!([210, 212, 216].map(|i| r.u16(B + i)), [256, 218, 0x13]);
                assert_eq!(r.u32(B + 132), 0);
                assert_eq!(vector(r, B + 120), [-2, 1, -1]);
                r.set_u16(B + 20, 0xc123);
                r.set_u32(A + 148, 0x1200);
                r.set_u8(A + 160, 2);
            },
            |program, value| {
                assert_eq!((program, value), (0x1200, 0x4123));
                r.set_u8(A + 160, 0);
            },
        );
        assert_eq!(r.u8(A + 160), 0);
    });
}

#[test]
fn entrance_and_destination_use_different_layer_signs_and_late_offsets() {
    fixture(0x480000, 0xa0000, |r| {
        let body = Actor::at(A).unwrap();
        let proxy = Actor::at(B).unwrap();
        assert_eq!(teleport::BYTES, 176);
        r.set_u8(DEF + 46, 0x80);
        r.set_u8(DEF + 47, 0xfe);
        r.set_u8(DEF + 49, 1);
        r.set_u16(DEF + 50, 1);
        r.set_u8(B + 22, class::PLAYER_PROXY);
        teleport::initialize(r, body, DEF, |_, rank| {
            match rank {
                -130 => r.set_u16(DEF + 44, 2),
                252 => r.set_u16(DEF + 54, 3),
                _ => panic!(),
            }
            rank
        });
        assert_eq!((r.u32(A + 164) as i32, r.u32(A + 84)), (-98, 300));
        assert!(teleport::accepts(r, body, proxy));
        // Alias the script field to the owner's new center to test when
        // the program key is sampled relative to the position update.
        let owner = A + 56;
        r.set_u32(B + 180, owner);
        r.set_u16(owner + 20, 0xc123);
        r.set_u32(owner + 40, C);
        r.set_u32(C + 52, C + 128);
        r.set_u32(A + 148, 0x22);
        r.set_u32(A + 160, 0x1234);
        teleport::enter(r, body, proxy, |script, number| {
            assert_eq!((script, number), (0x1234, 0x4123));
            r.set_u32(A + 148, 0);
        });
        assert_eq!(r.u32(A + 148), 0);
    });
}

#[test]
fn marker_releases_only_views_that_still_follow_it() {
    fixture(0x480000, 0xa0000, |r| {
        let body = Actor::at(A).unwrap();
        assert_eq!(screen::MARKER_BYTES, 208);
        for (slot, owner) in [(0, B), (1, C)] {
            r.set_player(slot, owner);
            r.set_u32(owner + pilots::BLOCK, owner);
        }
        r.set_u8(DEF + 36, 2);
        r.set_u8(DEF + 46, 0xa1);
        screen::marker(r, body, DEF);
        r.set_u16(A + 12, 75 | ((7 * 8 + 5) << 8));
        r.set_u16(A + 14, 76 | ((2 * 32 + 11) << 8));
        screen::tick_marker(r, body);
        assert_eq!(r.u32(A + 164), 5 << 21);
        assert_eq!(r.u8(A + 170), 0xab);
        assert_eq!([B, C].map(|i| r.u32(i + 768)), [A, A]);
        r.set_u32(C + 768, DEF);
        screen::attach(r, body, true);
        assert_eq!([B, C].map(|i| r.u32(i + 768)), [0, DEF]);
    });
}

#[test]
fn video_grid_truncates_signed_dimensions_and_releases_a_seen_stream_once() {
    use crate::stream::{
        SCREENS,
        portrait::{RADIO_FRAME, RADIO_STREAM},
    };

    fixture(0x480000, 0xa0000, |r| {
        let body = Actor::at(A).unwrap();
        assert_eq!(screen::VIDEO_BYTES, 288);
        r.set_u16(DEF + 36, (-9i16) as u16);
        r.set_u16(DEF + 38, 11);
        screen::video(r, body, DEF, |_| 0);
        assert_eq!(
            [168, 170, 194, 242, 280, 282].map(|i| signed(r, A + i)),
            [-4, 5, 2, -2, 4, -5]
        );
        let flags = body.flags(r);
        r.set_u32(SCREENS, 1);
        screen::request_video(r, body, 73);
        assert_eq!(r.u32(SCREENS), 2);
        screen::request_video(r, body, 0xffff8001);
        assert_eq!((body.flags(r), r.u32(SCREENS)), (flags | 8, 2));
        assert_eq!(r.u16(A + 164), 0x8001);
        r.set_u32(RADIO_STREAM, 0xffff8001);
        screen::tick_video(r, body);
        assert_eq!(r.u8(A + 160), 1);
        r.set_u32(RADIO_FRAME, 1);
        screen::tick_video(r, body);
        screen::tick_video(r, body);
        assert!(screen::visible(r, body));
        assert_eq!(r.u8(A + 160), 3);
        r.set_u32(RADIO_STREAM, 0x8001);
        screen::tick_video(r, body);
        screen::tick_video(r, body);
        assert!(!screen::visible(r, body));
        assert_eq!((body.flags(r), r.u32(SCREENS)), (flags, 1));
    });
}

mod manual_use {
    use super::*;
    use crate::records::fixture;
    use core::cell::Cell;

    const A: u32 = 0x510000;
    const B: u32 = A + 512;

    #[test]
    fn only_the_target_is_sign_extended_and_only_a_request_byte_polls_input() {
        fixture(A, 65536, |r| {
            let actor = Actor::at(A).unwrap();
            r.set_u16(A + 20, 0x8000);
            assert!(!can_use(r, 2, 0x8000, actor, 0));
            for code in 0..=u8::MAX {
                if code == 6 || !(1..=8).contains(&code) {
                    assert!(can_use(r, code, 0x8000, actor, 0xffff8000));
                    assert!(!can_use(r, code, 1, actor, 0x10001));
                    assert!(can_use(r, code, u16::MAX, actor, u32::MAX));
                }
            }
            r.set_player(0, B);
            r.set_u32(B + pilots::BLOCK, B + 256);
            r.set_u32(B + 256 + 64, 3);
            assert!(can_use(r, 6, 256, actor, 256));
            assert!(!can_use(r, 6, 384, actor, 384));
            assert!(!can_use(r, 6, 1, actor, 1));
        });
    }

    #[test]
    fn actor_numbers_team_masks_and_proxy_shots_keep_their_distinct_rules() {
        fixture(A, 65536, |r| {
            let actor = Actor::at(A).unwrap();
            r.set_u16(A + 20, 0x7fff);
            r.set_u8(A + 23, 3);
            assert!(can_use(r, 3, 3, actor, 0));
            for code in 0..=u8::MAX {
                r.set_u8(A + 22, code);
                r.set_u8(A + 24, code);
                assert!(can_use(r, 1, code.into(), actor, 0));
                assert_eq!(
                    can_use(r, 2, 0x7fff, actor, 0),
                    code != class::COMPOUND_PART
                );
                assert!(can_use(r, 4, code.into(), actor, 0));
                assert_eq!(can_use(r, 5, 0xfffe, actor, 0), code == 0);
                assert!(!can_use(r, 5, 0xffff, actor, 0));
                assert_eq!(
                    can_use(r, 8, 1, actor, 0),
                    matches!(code, class::PLAYER | class::PLAYER_PROXY)
                );
            }
            r.set_u8(A + 22, class::SHOT);
            assert!(!can_use(r, 7, 0, actor, 0));
            r.set_u32(A + 200, B);
            r.set_u8(B + 22, class::PLAYER);
            assert!(!can_use(r, 7, 0, actor, 0));
            r.set_u8(B + 22, class::PLAYER_PROXY);
            assert!(can_use(r, 7, u16::MAX, actor, 1));
        });
    }

    #[test]
    fn a_matching_player_slot_is_sampled_again_before_reading_its_latch() {
        fixture(A, 65536, |r| {
            let actor = Actor::at(A).unwrap();
            r.set_u32(A + pilots::BLOCK, A + 256);
            r.set_u32(B + pilots::BLOCK, B + 256);
            r.set_u32(B + 256 + 64, 3);
            r.set_player(0, A);
            r.set_player(1, B);
            r.set_u8(A + 22, class::PLAYER);
            assert!(can_use(r, 8, 1, actor, 1));
            let slot = Cell::new(A);
            assert!(!ready(r, actor, |index| {
                assert_eq!(index, 0);
                slot.replace(B)
            }));
            r.set_u8(A + 22, class::PLAYER_PROXY);
            assert!(!can_use(r, 8, 1, actor, 1));
            r.set_player(1, 0);
            assert!(can_use(r, 8, 1, actor, 1));
        });
    }
}
