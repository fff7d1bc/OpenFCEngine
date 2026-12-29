use super::layout::{
    SOURCE, shell,
    shot::{MODE, OPTIONS, RANGE, SUBTYPE},
};
use super::*;
use crate::{
    damage::{Packet, area::Blast},
    records::fixture,
    targeting::search::Query,
    weapons::launch::Projectile,
};
use std::cell::{Cell, RefCell};

const ACTOR: u32 = 0x491000;
const OWNER: u32 = 0x492000;
const OTHER: u32 = 0x493000;
const MODEL: u32 = 0x494000;
const CHILD: u32 = 0x495000;

#[derive(Default)]
struct World {
    lanes: Cell<u32>,
    lose_owner: Cell<bool>,
    replace_target: Cell<bool>,
    succeed: Cell<u32>,
    draws: Cell<u32>,
    events: RefCell<Vec<&'static str>>,
    blasts: RefCell<Vec<(u32, i32, u32)>>,
}

impl Motion for World {
    fn draw(&self) -> u32 {
        self.events.borrow_mut().push("draw");
        self.draws.set(self.draws.get() + 1);
        self.draws.get()
    }
    fn floor(&self, _: Records<'_>, _: Vec3) -> i32 {
        0
    }
    fn blocked(&self, _: Records<'_>, _: Vec3, _: Vec3, floors: bool) -> bool {
        assert!(floors);
        true
    }
    fn trace(&self, _: Records<'_>, _: Vec3, _: Vec3) -> Option<(u32, Vec3)> {
        None
    }
    fn field_height(&self, _: Records<'_>, _: u32) -> i32 {
        0
    }
    fn wreckage(&self, _: i32) {}
    fn effect(&self, _: Actor, code: u8) {
        assert_eq!(code, 7);
        self.events.borrow_mut().push("effect");
    }
    fn trigger(&self, _: Records<'_>, _: Actor) {
        self.events.borrow_mut().push("trigger");
    }
    fn allocate(&self, r: Records<'_>, bytes: u32) -> Option<Actor> {
        assert_eq!(bytes, 212);
        self.events.borrow_mut().push("allocate");
        let lane = self.lanes.get();
        self.lanes.set(lane + 1);
        if self.succeed.get() & (1 << lane) == 0 {
            return None;
        }
        let key = CHILD + lane * 256;
        r.set_u32(key, 88 + lane);
        r.set_u32(key + 8, 55 + lane);
        Actor::at(key)
    }
    fn retire(&self, _: Records<'_>, _: Actor) {
        self.events.borrow_mut().push("retire");
    }
}
impl Guidance for World {
    fn impact(&self, _: Records<'_>, _: Actor, _: u8, _: u16) {
        self.events.borrow_mut().push("impact");
    }
    fn find(&self, _: Records<'_>, _: Actor, _: Query) -> Option<Actor> {
        Actor::at(OTHER)
    }
    fn nearest(&self, _: Records<'_>, _: Actor, _: Option<Actor>, _: u32, _: u32) -> Option<Actor> {
        None
    }
    fn launch(&self, _: Records<'_>, _: Projectile) -> Option<Actor> {
        self.events.borrow_mut().push("launch");
        Actor::at(CHILD)
    }
    fn animate(&self, r: Records<'_>, actor: Actor, animation: u32, ticks: u32) {
        assert_eq!((actor.key(), animation, ticks), (ACTOR, ACTOR + 232, 1));
        self.events.borrow_mut().push("animate");
        r.set_u16(animation + 12, (-7i16) as u16);
        if self.lose_owner.get() {
            r.set_u32(OWNER + 8, 0);
        }
        if self.replace_target.get() {
            // The replacement occupies the same slot and shares the low ID word.
            r.set_u32(OTHER + 8, 0x10047);
        }
    }
    fn bounds(&self, _: Records<'_>, actor: Actor, frame: i32) {
        assert_eq!((actor.key(), frame), (ACTOR, -7));
        self.events.borrow_mut().push("bounds");
    }
}
impl Explosions for World {
    fn blast(&self, r: Records<'_>, actor: Actor, blast: Blast) {
        self.blasts.borrow_mut().push((
            blast.power,
            blast.radius,
            blast.source.map_or(0, Actor::key),
        ));
        r.set_u32(actor.key() + 188, (-9i32) as u32);
    }
    fn direct(&self, _: Records<'_>, actor: Actor, target: Actor, extra: u32) {
        assert_eq!((actor.key(), target.key(), extra), (ACTOR, OTHER, 901));
        self.events.borrow_mut().push("direct");
    }
}

fn setup(f: impl FnOnce(Records<'_>, &World, Actor, Actor)) {
    fixture(0x480000, 0xa0000, |r| {
        r.set_u32(0x4a2b58, 0x480000);
        r.set_u32(ACTOR + 8, 1);
        r.set_u32(ACTOR + 40, MODEL);
        r.set_u32(MODEL + 52, MODEL + 64);
        r.set_u16(ACTOR + HEALTH, 20);
        r.set_u16(ACTOR + POWER, 12);
        r.set_u32(ACTOR + SOURCE.key, OWNER);
        r.set_u32(ACTOR + SOURCE.id, 42);
        r.set_u32(OWNER + 8, 42);
        r.set_u32(OTHER + 8, 71);
        r.set_u16(OTHER + 20, 7);
        f(
            r,
            &World::default(),
            Actor::at(ACTOR).unwrap(),
            Actor::at(OTHER).unwrap(),
        );
    });
}

#[test]
fn shell_scatter_keeps_allocator_links_and_draws_only_for_successes() {
    for mask in 0u32..16 {
        setup(|r, world, actor, _| {
            world.succeed.set(mask);
            store_vector(r, ACTOR + 200, [0; 3]);
            r.set_u8(ACTOR + 180, 20);
            r.set_u8(ACTOR + 181, 7);
            r.set_u32(ACTOR + 172, 300);
            r.set_u32(ACTOR + 160, 16384);
            tick(r, world, handler::SPLIT, actor, 1);
            let mut expected = Vec::new();
            for lane in 0..4 {
                expected.push("allocate");
                if mask & (1 << lane) == 0 {
                    continue;
                }
                expected.extend(["draw", "draw", "draw", "effect"]);
                let key = CHILD + lane * 256;
                assert_eq!((r.u32(key), r.u32(key + 8)), (88 + lane, 55 + lane));
                assert_eq!((r.u8(key + 180), r.u8(key + 34)), (4, 255));
                assert_eq!((r.u32(key + 168) as i32) < 0, lane & 2 == 0);
                assert_eq!(r.u32(key + 160) < 16384, lane & 1 == 0);
            }
            assert_eq!(world.events.take(), expected);
            assert_eq!(world.draws.get(), mask.count_ones() * 3);
            assert_eq!(actor.health(r), -1);
        });
    }
}

#[test]
fn stale_split_source_stops_companions_even_with_a_fallback_target() {
    setup(|r, world, actor, _| {
        r.set_u32(ACTOR + SOURCE.id, 41);
        r.set_u32(ACTOR + 196, OTHER);
        r.set_u8(ACTOR + SUBTYPE, 18);
        r.set_u8(ACTOR + 221, 255);
        r.set_u16(ACTOR + RANGE, 512);
        r.set_u32(ACTOR + POSITION, 0x3001);
        tick(r, world, handler::SHOT, actor, 1);
        assert!(world.events.take().is_empty());
        assert_eq!(r.u8(ACTOR + SUBTYPE), 3);
        assert_eq!(r.u32(ACTOR + SOURCE.key), 0);
    });
}

#[test]
fn tagged_numbers_and_direct_parents_apply_to_distinct_handlers() {
    setup(|r, _, actor, other| {
        assert_eq!(
            (
                size(handler::SHOT),
                size(handler::SPLIT),
                size(handler::MINE)
            ),
            (252, 212, 212)
        );
        for tag in [0, 0x4000, 0x8000, 0xc000] {
            r.set_u16(OWNER + 20, 7 | tag);
            assert!(!accepts(r, handler::SHOT, actor, other));
            assert_eq!(accepts(r, handler::MINE, actor, other), tag != 0);
        }
        r.set_u16(OWNER + 20, 8);
        for (class, field) in [(18, 180), (21, 236)] {
            r.set_u8(OWNER + 22, class);
            r.set_u32(OWNER + field, OTHER);
            assert!(!accepts(r, handler::SHOT, actor, other));
            r.set_u32(OWNER + field, 0);
            assert!(accepts(r, handler::SHOT, actor, other));
        }
        r.set_u8(OTHER + 22, 2);
        r.set_u32(ACTOR + SOURCE.key, 0);
        assert!(!accepts(r, handler::SHOT, actor, other));
        let packet = Packet {
            id: 0,
            source: OTHER,
            amount: 10,
            flags: 1,
        };
        assert!(!packet_allowed(r, actor, packet));
        assert!(packet_allowed(r, actor, Packet { flags: 0, ..packet }));
        assert!(!packet_allowed(
            r,
            actor,
            Packet {
                flags: 0,
                source: 0,
                ..packet
            }
        ));
        r.set_u8(OTHER + 24, 2);
        assert!(packet_allowed(r, actor, packet));
    });
}

#[test]
fn field_cost_is_signed_with_a_minimum_and_unsigned_falloff() {
    setup(|r, world, actor, other| {
        r.set_u8(ACTOR + SUBTYPE, 21);
        r.set_u8(OTHER + 22, 14);
        r.set_u8(OTHER + 160, 8);
        contact(r, handler::SHOT, actor, other);
        assert_eq!(actor.health(r), 20);
        r.set_u8(OTHER + 160, 0);
        for health in [i16::MIN, -1, 0, 1, 2, 7, i16::MAX] {
            for power in [i16::MIN, -1, 0, 1, 2, 7, i16::MAX] {
                r.set_u16(ACTOR + HEALTH, 20);
                r.set_u16(OTHER + HEALTH, health as u16);
                r.set_u16(OTHER + POWER, power as u16);
                contact(r, handler::SHOT, actor, other);
                assert_eq!(actor.health(r), 20 - health.max(power).max(2));
                assert_eq!(r.u32(ACTOR + MODE), 4);
            }
        }
        r.set_u16(ACTOR + 208, 2);
        r.set_u8(ACTOR + OPTIONS, 1);
        r.set_u32(ACTOR + POSITION, 65536);
        for range in [512, 0, 256, u16::MAX] {
            r.set_u16(ACTOR + RANGE, range);
            detonate(r, world, handler::SHOT, actor, 0);
        }
        assert_eq!(
            world.blasts.take(),
            [(6, 512, OWNER), (12, 512, OWNER), (12, 512, OWNER)]
        );
        r.set_u32(ACTOR + 188, 1200);
        detonate(r, world, handler::MINE, actor, 0);
        assert_eq!(r.u32(ACTOR + 104) as i32, -5);
    });
}

#[test]
fn a_wrapped_distance_can_reach_only_the_saved_shell_target() {
    setup(|r, world, actor, _| {
        r.set_u32(ACTOR + shell::TARGET.key, OTHER);
        r.set_u32(ACTOR + shell::TARGET.id, 70);
        r.set_u32(OTHER + 92, i32::MAX as u32);
        r.set_u32(OTHER + 96, 65536);
        detonate(r, world, handler::SPLIT, actor, 901);
        assert!(world.events.take().is_empty());
        r.set_u32(ACTOR + shell::TARGET.id, 71);
        detonate(r, world, handler::SPLIT, actor, 901);
        assert_eq!(world.events.take(), ["direct"]);
        assert_eq!(r.u16(ACTOR + POWER), 0);
    });
}

#[test]
fn short_circuits_do_not_read_unmapped_contact_fields() {
    // At the end of the page only the number is readable. A parent
    // exclusion never needs the candidate's class or team.
    fixture(0x490000, 0x1000 + 22, |r| {
        let edge = Actor::at(ACTOR).unwrap();
        let base = Actor::at(0x490000).unwrap();
        let source = Actor::at(0x490100).unwrap();
        assert!(!accepts(r, handler::SPLIT, edge, base));
        r.set_u32(base.key() + SOURCE.key, source.key());
        assert!(!accepts(r, handler::MINE, base, edge));
        r.set_u8(source.key() + 22, 18);
        r.set_u32(source.key() + PROXY_OWNER, edge.key());
        assert!(!accepts(r, handler::SHOT, base, edge));
        let packet = Packet {
            id: 0,
            source: edge.key(),
            amount: 2,
            flags: 0,
        };
        assert!(packet_allowed(r, base, packet));
        let class_only = Actor::at(0x490000 - 22).unwrap();
        r.set_u32(base.key() + SOURCE.key, 0);
        r.set_u8(class_only.key() + 22, 15);
        assert!(!accepts(r, handler::MINE, base, class_only));
    });
}

#[test]
fn owner_exclusion_ignores_only_two_number_tags() {
    setup(|r, _, actor, other| {
        r.set_u16(OWNER + 20, 0x4112);
        for bit in 0..16 {
            r.set_u16(OTHER + 20, 0x4112 ^ (1 << bit));
            assert_eq!(accepts(r, handler::SHOT, actor, other), bit < 14);
        }
    });
}

#[test]
fn mine_settling_checks_every_axis_and_bounces_after_wrapped_products() {
    setup(|r, world, actor, _| {
        let values = [
            i32::MIN,
            -7000,
            -6144,
            -6143,
            0,
            6143,
            6144,
            7000,
            0x40000000,
        ];
        for x in values {
            for y in values {
                for z in values {
                    r.set_u32(ACTOR + 84, 0);
                    r.set_u8(ACTOR + 208, 0);
                    r.set_u32(ACTOR + 196, 100);
                    store_vector(r, ACTOR + 160, [x, y, z]);
                    tick(r, world, handler::MINE, actor, 1);
                    let stop = [x, y, z].iter().all(|v| v.wrapping_abs() < 6144);
                    let scaled = |v: i32, k: i64| ((i64::from(v) * k) as i32) / 8;
                    let expected = if stop {
                        [0; 3]
                    } else {
                        [scaled(x, 7), scaled(y, -5), scaled(z, 7)]
                    };
                    assert_eq!(r.u8(ACTOR + 208), u8::from(stop));
                    assert_eq!(vector(r, ACTOR + 160), expected);
                }
            }
        }
    });
}

#[test]
fn all_mine_state_bits_survive_wait_or_trigger_and_rearm() {
    setup(|r, world, actor, _| {
        r.active().set(0, Actor::at(OTHER));
        r.set_u8(OTHER + TEAM, 1);
        for state in 0..=u8::MAX {
            r.active().set_count(1);
            r.set_u8(ACTOR + 208, state);
            r.set_u16(ACTOR + 210, 4096);
            store_vector(r, ACTOR + POSITION, [0, 65536, 0]);
            store_vector(r, OTHER + 92, [0, 65536, 0]);
            tick(r, world, handler::MINE, actor, 1);
            assert_eq!(world.events.take(), ["trigger"]);
            assert_eq!(r.u8(ACTOR + 208), (state & !1) | 2);
            assert_eq!(r.u32(ACTOR + 196), 299);
            assert_eq!(r.u16(ACTOR + 210), 0);
            assert_eq!(r.u8(ACTOR + 209), 1);
            r.set_u8(ACTOR + 208, state | 1);
            tick(r, world, handler::MINE, actor, 299);
            assert_eq!(r.u8(ACTOR + 208), state | 1);
            assert_eq!(actor.health(r), -1);
        }
    });
}

#[test]
fn reflected_shot_keeps_the_saved_target_id_and_copies_only_the_operand_word() {
    setup(|r, world, shot, trigger| {
        r.set_u32(OWNER + 8, 0x1234_abcd);
        r.set_u32(ACTOR + 204, 0x1234_abcd);
        r.set_u32(ACTOR + 192, trigger.id(r));
        r.set_u32(ACTOR + 196, trigger.key());
        r.set_u16(ACTOR + 218, 1500);
        store_vector(r, ACTOR + MOTION, [-3, 5, 65_536]);

        redirect(r, shot, trigger);
        assert_eq!(r.u32(ACTOR + 200), trigger.key());
        assert_eq!(r.u32(ACTOR + 204), trigger.id(r));
        assert_eq!(r.u32(ACTOR + 196), OWNER);
        assert_eq!(r.u32(ACTOR + 192), 71);
        assert_eq!(r.u16(ACTOR + 216), 0xabcd);
        assert_eq!(r.u16(ACTOR + 218), 1500);
        assert_eq!(vector(r, ACTOR + MOTION), [-2, 2, 32_768]);
        assert_eq!(r.u32(ACTOR + 224), 1);

        // The old source has a different identity. The next update
        // drops tracking while retaining the target pair for later use.
        tick(r, world, handler::SHOT, shot, 1);
        assert_eq!(r.u32(ACTOR + 224), 0);
        assert_eq!((r.u32(ACTOR + 196), r.u32(ACTOR + 192)), (OWNER, 71));
    });
}

#[test]
fn guided_shot_checks_owner_and_target_after_animation() {
    for lose_owner in [false, true] {
        for replace_target in [false, true] {
            setup(|r, world, shot, target| {
                let clip = MODEL + 160;
                r.set_u32(MODEL + 16, clip);
                r.set_u32(ACTOR + 236, clip);
                r.set_u8(clip + 1, 1);
                r.set_u32(ACTOR + 192, target.id(r));
                r.set_u32(ACTOR + 196, target.key());
                r.set_u16(ACTOR + 218, 1500);
                r.set_u32(ACTOR + 224, 1);
                store_vector(r, OTHER + crate::actors::fields::CENTER, [0, 0, 65536]);
                store_vector(r, ACTOR + MOTION, [0, 0, 65536]);
                world.lose_owner.set(lose_owner);
                world.replace_target.set(replace_target);

                tick(r, world, handler::SHOT, shot, 1);
                assert_eq!(world.events.take(), ["animate", "bounds"]);
                assert_eq!(r.u32(ACTOR + 200), if lose_owner { 0 } else { OWNER });
                assert_eq!(r.u32(ACTOR + 204), 42);
                assert_eq!(r.u32(ACTOR + 224), u32::from(!replace_target));
                assert_eq!((r.u32(ACTOR + 196), r.u32(ACTOR + 192)), (OTHER, 71));
            });
        }
    }
}
