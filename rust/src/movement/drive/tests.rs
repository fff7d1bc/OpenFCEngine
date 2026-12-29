use super::super::{Footprint, WallHit};
use super::*;
use crate::actors::SESSION;
use crate::records::fixture;

const ACTOR: u32 = 0x4b0000;
const PILOT: u32 = 0x4b1000;
const SOLID: u32 = 0x4b2000;
const DECK: u32 = 0x4b3000;
const PEER: u32 = 0x4b4000;
const SETTINGS: u32 = 0x4b5000;

fn player(test: impl FnOnce(Driver<'_>)) {
    fixture(0x480000, 0xa0000, |r| {
        r.set_u32(ACTOR + PROXY, PEER);
        r.set_u32(ACTOR + 40, 0x4b7000);
        r.set_u32(0x4b7000 + 52, 0x4b8000);
        r.set_u32(ACTOR + PROFILE, PILOT);
        r.set_u32(ACTOR + 204, 0x4b6000);
        r.set_u32(PILOT + BOX, SOLID);
        r.set_u32(PILOT + NORMAL + 4, 65536);
        r.set_u32(ACTOR + FACING + 8, 65536);
        r.set_u32(SESSION, SETTINGS);
        r.set_u32(PLAYER_COUNT, 1);
        r.set_u16(0x48b8c8 + 2048, 32768);
        r.set_u32(0x4a2b58, 0x4c0000);
        test(Driver::new(r, Actor::at(ACTOR).unwrap()));
    });
}

#[derive(Default)]
pub(super) struct Floor {
    queries: usize,
    events: Vec<u32>,
}

impl World for Floor {
    fn hit(&mut self, _: Actor, _: i32, _: u32) {
        panic!("unexpected actor contact")
    }
    fn edges(&mut self, _: Records<'_>, _: &Footprint, _: &Footprint) -> [WallHit; 8] {
        self.events.push(1000);
        [WallHit::default(); 8]
    }
}

impl Services for Floor {
    fn floor(&mut self, _: Vec3, normal: Option<&mut Vec3>, _: bool) -> Ground {
        *normal.unwrap() = [0, 65536, 0];
        Ground {
            height: 0,
            material: 0,
            support: None,
        }
    }
    fn ceiling(&mut self, _: Vec3, _: Vec3) -> bool {
        panic!("unexpected ceiling query")
    }
    fn yaw(&mut self, platform: Actor, handler: u32) -> u32 {
        assert_eq!((platform.key(), handler), (DECK, 73));
        self.queries += 1;
        if self.queries == 3 { 9999 } else { 0 }
    }
    fn impact(&mut self, _: Actor, _: u32, _: u16) {
        panic!("unexpected impact")
    }
    fn select(&mut self, _: Track, clip: u8, _: Selection) {
        self.events.push(2000 + u32::from(clip));
    }
    fn advance(&mut self, _: Actor, _: Track, _: u32, _: Transition) -> u32 {
        (24 << 13) | (9 << 1)
    }
    fn bounds(&mut self, _: Actor, _: i16) {
        self.events.push(3000);
    }
    fn sound(&mut self, _: Actor, event: u32) {
        self.events.push(event);
    }
    fn follow(&mut self, _: Actor, event: u32) {
        self.events.push(event);
    }
}

#[test]
fn moving_support_translates_only_on_return_and_can_repeat_the_query() {
    player(|driver| {
        let r = driver.r;
        let mut world = Floor::default();
        let deck = Actor::at(DECK);
        r.set_u32(DECK + 4, 73);
        r.set_u32(DECK + POSITION, 175);
        r.set_u32(ACTOR + POSITION, 500);
        driver.carry(&mut world, deck);
        assert_eq!((driver.position()[0], world.queries), (500, 1));
        r.set_u32(DECK + POSITION, 125);
        driver.carry(&mut world, deck);
        assert_eq!((driver.position()[0], world.queries), (450, 2));
        driver.carry(&mut world, deck);
        assert_eq!(world.queries, 4);
        driver.carry(&mut world, None);
        assert_eq!(r.u32(ACTOR + 196), 0);
    });
}

#[test]
fn walker_velocity_wraps_before_the_fall_limit_and_steps_round_down() {
    let velocity = forces::accelerated([i32::MAX, i32::MAX, -256], [1, 1, -1]);
    assert_eq!(velocity, [i32::MIN, -0xc0000, -257]);
    assert_eq!(velocity.map(ground::displacement), [-0x800000, -3072, -2]);
    player(|driver| {
        let r = driver.r;
        use crate::terrain::level::{MAP_X, MAP_Z};
        for key in [MAP_X, MAP_Z] {
            r.set_u32(key + 4, 1 << 17);
        }
        let mut world = Floor::default();
        store_vector(r, ACTOR + POSITION, [32768, 0, 32768]);
        for distance in [384, 624, 774] {
            let before = driver.position();
            assert_eq!(driver.walk(&mut world, 1, Actions::FORWARD), 0);
            assert_eq!(driver.position(), [32768, 0, before[2] + distance]);
        }
    });
}

#[test]
fn map_inset_and_step_order_survive_a_form_switch() {
    player(|driver| {
        let r = driver.r;
        let mut world = Floor::default();
        r.set_u32(0x4a3aec, 24000);
        r.set_u32(0x4a3af4, 12000);
        r.set_u32(ACTOR + POSITION + 8, 24000);
        assert_eq!(driver.walk(&mut world, 1, 0x40000000), 0);
        assert_eq!(driver.position(), [2048, 0, 21952]);
        assert_eq!(world.events, [1000, 2008, 9, 0, 24, 3000]);
        world.events.clear();
        store_vector(r, PILOT + VELOCITY, [0; 3]);
        assert_eq!(driver.hover(&mut world, 8, 2, 0), 0);
        assert_eq!(world.events, [40, 1000, 1000]);
    });
}

#[test]
fn material_scales_walk_and_cooperative_travel_measures_distance() {
    use controls::Turn;
    player(|driver| {
        let r = driver.r;
        r.set_u32(PLAYER_COUNT, 2);
        r.set_player(1, PEER);
        r.set_u32(PEER + POSITION + 8, 7500);
        let force = driver.thrust(1000, false, Turn::Neither);
        assert_eq!(driver.walk_force(force), [0, 0, 1000]);
        assert_eq!(r.u32(0x50e368), 7500);
        r.set_u8(PILOT + TRACTION, 3);
        assert_eq!(driver.walk_force(force), [0, 0, 117]);
        r.set_u32(SETTINGS + 92, 1);
        r.set_u32(PEER + POSITION + 8, 1);
        assert_eq!(driver.thrust(1000, true, Turn::Right), [1000, 0, 0]);
        assert_eq!(r.u32(0x50e368), 7500);
        driver.set_mode(Mode::LAUNCH);
        assert_eq!(driver.walk_force([0, 27, 0]), [0, 27 - 0x9800, 0]);
    });
}

#[test]
fn positive_lift_is_cleared_only_after_losing_an_eighth() {
    player(|driver| {
        let r = driver.r;
        let mut force = [0; 3];
        assert!(!driver.consume(&mut force));
        for (vertical, expected) in [
            (292, 256),
            (293, 0),
            (-293, -257),
            (-7, -7),
            (0, 0),
            (i32::MAX, 0),
            (i32::MIN, -1879048192),
        ] {
            store_vector(r, PILOT + PUSH, [-8192, 0, 0]);
            store_vector(r, PILOT + VELOCITY, [0, vertical, -17]);
            force = [0; 3];
            assert!(driver.consume(&mut force));
            assert_eq!(force, [-8192, 0, 0]);
            assert_eq!(driver.velocity(), [0, expected, -15]);
            assert_eq!(vector(r, PILOT + PUSH), [0; 3]);
            assert!(!driver.consume(&mut force));
        }
    });
}

#[test]
fn airborne_then_form_penalties_round_down_separately() {
    player(|driver| {
        let r = driver.r;
        let samples = [
            [i32::MIN, -1073741824, -536870912],
            [-5, -3, -2],
            [-1, -1, -1],
            [0, 0, 0],
            [1, 0, 0],
            [7, 3, 1],
            [i32::MAX, 1073741823, 536870911],
        ];
        for sample in samples {
            for airborne in 0..=1 {
                for reduced in 0..=1 {
                    driver.set_flags(airborne);
                    r.set_u8(PILOT + FORM, reduced);
                    store_vector(r, PILOT + PUSH, [0, 0, sample[0]]);
                    let mut force = [0; 3];
                    assert_eq!(driver.consume(&mut force), sample[0] != 0);
                    assert_eq!(force[2], sample[usize::from(airborne + reduced)]);
                }
            }
        }
        // A nonzero surface and a changed form together still halve once.
        driver.set_flags(0);
        r.set_u8(PILOT + TRACTION, 3);
        store_vector(r, PILOT + PUSH, [-5, 0, 0]);
        let mut force = [100, 0, 0];
        assert!(driver.consume(&mut force));
        assert_eq!(force, [97, 0, 0]);
    });
}

#[test]
fn stance_lowers_the_ceiling_and_preserves_the_base() {
    player(|driver| {
        let mut world = Floor::default();
        for (actions, center, extent) in [(0x0a000000, 229, 179), (0, 319, 269)] {
            driver.walk(&mut world, 1, actions);
            assert_eq!(driver.r.u16(SOLID + 8 + 2), center);
            assert_eq!(driver.r.u16(SOLID + 8 + 8), extent);
        }
    });
}

#[test]
fn wall_turns_and_damage_read_signed_fields() {
    assert_eq!(surface::deflect(0, 3), u16::MAX);
    assert_eq!(surface::deflect(700, 3), 708);
    player(|driver| {
        driver.r.set_u16(ACTOR + 30, 400);
        assert_eq!(driver.landing_damage(0x93333), 0);
        assert_eq!(driver.landing_damage(-65536), 0);
        let hard = driver.landing_damage(0x300000);
        assert_ne!(hard, 0);
        assert_eq!(driver.landing_damage(0x400000), hard);
        driver.r.set_u32(SETTINGS + 8, 3);
        assert_eq!(driver.landing_damage(0x300000), 0);
    });
}

impl FormServices for Floor {
    fn denied(&mut self, _: Actor) {
        self.events.push(42);
    }
    fn dismiss(&mut self, guide: Actor) {
        self.events.push(guide.key());
    }
}

#[test]
fn command_masks_keep_low_bits_until_movement_is_restricted() {
    for bits in 0..65536u32 {
        let held = bits << 16 | 0xa55a;
        let input = Actions(held);
        assert_eq!(input.local(false).0, held);
        assert_eq!(input.local(true).0, 0);
        assert_eq!(input.toggle(), held & 0x0280_0000 == 0x0280_0000);
        let opposing = held & 0x0030_0000 == 0x0030_0000;
        assert_eq!(
            input.cancel_opposed().0,
            if opposing { held & !0x0030_0000 } else { held }
        );
        assert_eq!(input.during_change().0, held & 0x054c_0000);
        assert_eq!(input.view_only().0, held & 0x000c_0000);
    }
}

#[test]
fn form_blend_keeps_signed_direction_and_wrapped_height() {
    player(|driver| {
        let r = driver.r;
        let mut world = Floor::default();
        r.set_u8(PILOT + FORM, 1);
        r.set_u8(PILOT + REQUESTED_FORM, 1);
        r.set_u32(PILOT + 188, 0x80000);
        r.set_u8(PILOT + 192, 0x80);
        // Reverse from a large partial blend. Zero elapsed still updates
        // both tracks and discards the high bits of the signed lift.
        let motion: Motion = driver.drive(&mut world, 0, 0);
        assert!(!motion.started_change);
        assert_eq!(motion.landing_damage, 0);
        assert_eq!(driver.position()[1], -32768);
        assert_eq!(r.u8(PILOT + 192), 0x80);
        driver.drive(&mut world, 1, 0);
        assert_eq!(r.u32(PILOT + 188), 0x80000 - 160);
        assert_eq!(driver.position()[1], 32758);

        // A positive direction with a wrapped negative result does not
        // finish the transition even though its unsigned bits exceed one.
        r.set_u32(PILOT + 188, 0);
        r.set_u8(PILOT + 192, 127);
        driver.drive(&mut world, u32::MAX, 0);
        assert_eq!(r.u32(PILOT + 188), 0u32.wrapping_sub(160));
        assert_eq!(r.u8(PILOT + 192), 127);
        assert_eq!(driver.position()[1], -10);
    });
}

#[test]
fn the_first_hover_step_can_land_and_report_both_results() {
    player(|driver| {
        let r = driver.r;
        let mut world = Floor::default();
        r.set_u16(ACTOR + MAX_HEALTH, 400);
        driver.set_flags(AIRBORNE);
        r.set_u32(PILOT + VELOCITY + 4, (-0xb0000i32) as u32);
        r.set_u8(PILOT + REQUESTED_FORM, 1);
        let motion = driver.drive(&mut world, 8, 1);
        assert!(motion.started_change);
        assert_eq!(motion.landing_damage, 291);
        assert_eq!(r.u8(PILOT + FORM), 1);
        assert_eq!(driver.mode(), Mode::HARD_LANDING);
    });
}

#[test]
fn reset_builds_private_shape_and_selects_hover_only_for_exact_form() {
    player(|driver| {
        let r = driver.r;
        let mut world = Floor::default();
        for form in 0..=u8::MAX {
            world.events.clear();
            r.set_u8(PILOT + FORM, form);
            r.set_u32(PILOT + 48, 0xface);
            r.set_u16(PILOT + 164, 0xcafe);
            r.set_u32(PILOT + VELOCITY, 42);
            r.set_u16(PILOT + 208, 98);
            r.set_u16(PILOT + 792, 99);
            driver.reset(&mut world, |instance, data| {
                assert_eq!((instance, data), (PILOT + 604, PILOT + 680));
                assert_eq!(r.u32(data + 52), data + 60);
                assert_eq!(r.u32(data + 60), 1);
            });
            assert_eq!(
                world.events,
                if form == 1 {
                    [2013, 2001, 3000, 3000]
                } else {
                    [2000, 2000, 3000, 3000]
                }
            );
            assert_eq!(r.u16(ACTOR + HEIGHT), if form == 1 { 4096 } else { 0 });
            assert_eq!(r.u32(PILOT + 188), if form == 1 { 65536 } else { 0 });
            assert_eq!(r.u32(PILOT + 48), 0xface);
            assert_eq!(r.u16(PILOT + 164), 0xcafe);
            assert_eq!(driver.velocity(), [0; 3]);
            assert_eq!((r.u16(PILOT + 208), r.u16(PILOT + 792)), (0, 0));
        }
    });
}
