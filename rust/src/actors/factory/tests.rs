use super::*;
use crate::records::fixture;

const OWNER: u32 = 0x490000;
const CHILD: u32 = 0x490200;
const DEFINITION: u32 = 0x490400;
const OTHER: u32 = 0x490600;
const SLOT: u32 = 0x490800;
const MODEL: u32 = 0x490900;
const BOXES: u32 = 0x490a00;

struct Host<'a>(Records<'a>);
impl Services for Host<'_> {
    fn effect(&self, _: Records<'_>, actor: Actor) {
        assert_eq!(actor.key(), CHILD);
        self.0.set_u32(SLOT, MODEL);
        self.0.set_u8(DEFINITION + 4, class::LINKED_MODEL);
    }
    fn clip(&self, _: Records<'_>, header: u32, track: u32) {
        assert_eq!((header, track), (7, CHILD + 200));
        self.0.set_u32(CHILD + 236, OTHER);
    }
    fn socket(&self, r: Records<'_>, _: Shape, slot: u32) -> Vec3 {
        r.set_u8(OWNER + U_SHIFT, 19);
        [slot as i32, 11, 12]
    }
    fn spawn(&self, r: Records<'_>, seed: Seed, child: Child) -> u32 {
        let body = Actor::at(CHILD).unwrap();
        match child {
            Child::Linked(link) => linked(r, self, body, Source::Linked(link)),
            Child::Part(start) => {
                let expected = i32::from(r.u16(DEFINITION + 72) as i16) * 256;
                assert_eq!(start.speed, expected);
                assert_eq!(seed.flags, r.u32(OWNER + 36) & 0x7fff_dfff);
                part(r, self, body, seed, start)
            }
            Child::Proxy(owner) => proxy(r, self, body, seed, owner.key()),
            Child::Remains(wreck) => remains(r, self, body, seed, wreck),
        }
        CHILD
    }
    fn prop(&self, _: Records<'_>, _: u32, _: u32, duration: u32, _: u32) -> bool {
        assert_eq!(duration, u32::MAX);
        self.0.set_u32(OWNER + 36, 0);
        false
    }
    fn tag(&self, _: u32, _: u8, _: u32, _: u32) -> u8 {
        17
    }
    fn ranked(&self, _: Records<'_>, _: Vec3, rank: i32) -> i32 {
        assert_eq!(rank, -3);
        10
    }
    fn ground(&self, _: Records<'_>, _: Vec3) -> (i32, Vec3) {
        unreachable!()
    }
}

#[test]
fn live_descriptor_reads_observe_the_earlier_writes() {
    fixture(0x480000, 0x20000, |r| {
        let actor = Actor::at(CHILD).unwrap();
        r.set_u16(CHILD + HEALTH, 0x2345);
        r.set_u8(CHILD + 31, 0xff);
        r.set_u32(CHILD + 12, 0x1234_5678);
        let source = Source::Loaded(Setup {
            handler: handler::RIG,
            references: 0,
            definition: CHILD,
            hooks: 0,
        });
        initialize(r, &Host(r), actor, source);
        // The source health is now the team and the clamped level.
        assert_eq!(actor.health(r), 0x0f45);
        // Clearing the inbox touches only each command byte.
        assert_eq!(r.u32(CHILD + POSITION + 4), 0x1200_5600);
    });
}

#[test]
fn replacement_parent_selects_the_space_but_keeps_the_authored_angle() {
    fixture(0x480000, 0x20000, |r| {
        let owner = Actor::at(OWNER).unwrap();
        r.set_u8(OWNER + U_SHIFT, 7);
        r.set_u16(OWNER + 298, 0x1234);
        r.set_u16(OTHER + 280, 0x1000);
        r.set_u16(DEFINITION + 74, i16::MIN as u16);
        r.set_u8(DEFINITION + 76, 0x22);
        r.set_u32(MODEL + 16, 7);
        r.set_u32(MODEL + 52, BOXES);
        create_part(r, &Host(r), owner, DEFINITION, 0, SLOT, false);
        assert_eq!(r.u32(CHILD + 236), OTHER);
        assert_eq!(r.u16(CHILD + 220), 0x234);
        assert_eq!(r.u8(CHILD + U_SHIFT), 7);
        assert_eq!(r.u32(CHILD + POSITION), 2);
        r.set_u8(OWNER + U_SHIFT, 7);
        attach(r, &Host(r), owner);
        assert_eq!(r.u8(CHILD + U_SHIFT), 19);
        assert_eq!(r.u32(CHILD + POSITION), 0);
    });
}

#[test]
fn layout_is_selected_before_effects_but_prop_fallback_reads_live_flags() {
    fixture(0x480000, 0x20000, |r| {
        let actor = Actor::at(CHILD).unwrap();
        let host = Host(r);
        r.set_u8(DEFINITION + 4, class::TURRET);
        r.set_u8(DEFINITION + 52, 0xff);
        r.set_u16(DEFINITION + 58, (-2i16) as u16);
        r.set_u32(OTHER + 8, DEFINITION);
        for source in [
            Source::Order(OTHER),
            Source::Linked(Link {
                definition: DEFINITION,
                model_slot: 0,
                remains_slot: 0,
            }),
        ] {
            r.set_u8(DEFINITION + 4, class::TURRET);
            if let Source::Linked(link) = source {
                assert_eq!(host.spawn(r, Seed::default(), Child::Linked(link)), CHILD);
            } else {
                linked(r, &host, actor, source);
            }
            assert_eq!(r.u8(DEFINITION + 4), class::LINKED_MODEL);
            assert_eq!(r.u32(CHILD + POSITION + 4) as i32, -22);
        }
        let owner = Actor::at(OWNER).unwrap();
        owner.set_flags(r, 0x1800);
        let boundary = CHILD + crate::actors::parts::REMAINS_BYTES;
        r.set_u32(boundary, 0xdead_beef);
        create_remains(r, &host, owner);
        assert_eq!(r.u32(boundary), 0xdead_beef);
        assert_eq!(actor.flags(r), 0x0100_0000 | 209);
        assert_eq!(r.u8(CHILD + TEAM), 17);
    });
}

#[test]
fn signed_headings_speed_and_socket_selection_use_the_authored_halfwords() {
    fixture(0x480000, 0x20000, |r| {
        let owner = Actor::at(OWNER).unwrap();
        let host = Host(r);
        for bits in 0..=u16::MAX {
            let flags = bits as u8;
            owner.set_flags(
                r,
                if bits == 0 {
                    u32::MAX
                } else {
                    1u32 << (bits & 31)
                },
            );
            r.set_u8(OWNER + DAMAGE_KIND, flags);
            r.set_u16(DEFINITION + 72, bits);
            r.set_u16(DEFINITION + 74, bits);
            r.set_u8(DEFINITION + 76, flags);
            r.set_u8(OWNER + 166, 101);
            create_part(r, &host, owner, DEFINITION, 0, 0, false);
            let limited = (0x8000..=0xfffd).contains(&bits);
            let home = if limited {
                0u16.wrapping_sub(bits)
            } else {
                bits
            };
            assert_eq!(r.u16(CHILD + 228), home);
            assert_eq!(r.u16(CHILD + 232) & 0x4000 != 0, limited);
            assert_eq!(
                r.u8(CHILD + 230),
                if matches!(flags % 8, 2 | 3) { 2 } else { 0 }
            );
            assert_eq!(r.u8(CHILD + 166), if flags & 4 == 0 { 101 } else { 0 });
            assert_eq!(r.u8(CHILD + DAMAGE_KIND), flags % 16);
        }
    });
}

#[test]
fn signed_socket_rates_truncate_before_shifting() {
    // Independent high product with signed correction for division
    // by 218. The correction precedes the final arithmetic shift.
    for (x, _) in crate::geometry::scalar_samples() {
        let product = (i64::from(x) * 0x964f_da6d).div_euclid(1 << 39);
        let rounded = product + i64::from(product < 0);
        assert_eq!(children::socket_rate(x), rounded.div_euclid(16) as i32);
    }
}

#[test]
fn detached_parts_preserve_inherited_attachment_and_clear_lost_lock() {
    let cases = [
        (0xa00001, 0),
        (0x800000, 0x20001),
        (0xa00000, 0x20001),
        (0x800000, 0x20001),
    ];
    for control in 0..=u8::MAX {
        let i = (control & 1) + 2 * ((control >> 6) & 1);
        let (set, clear) = cases[usize::from(i)];
        for mask in 0..32 {
            let mut input = 0;
            for (bit, flags) in [1, 0x20000, 0x200000, 0x800000, !0xa20001]
                .into_iter()
                .enumerate()
            {
                if mask & (1 << bit) != 0 {
                    input |= flags;
                }
            }
            assert_eq!(children::part_flags(input, control), (input | set) & !clear);
        }
    }
}
