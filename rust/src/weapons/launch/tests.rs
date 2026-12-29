use super::*;
use crate::{records::fixture, weapons::Prediction};
use std::cell::RefCell;

const SOURCE: u32 = 0x491000;
const CHILD: u32 = 0x492000;
const TARGET: u32 = 0x493000;
const MODEL: u32 = 0x494000;
const PLAYER: u32 = 0x495000;
const SLOT: u32 = 0x496000;
const AMOUNT: u32 = 0x497001;

struct Host<'a> {
    r: Records<'a>,
    order: RefCell<Vec<&'static str>>,
}

impl Events for Host<'_> {
    fn draw(&self) -> u32 {
        self.order.borrow_mut().push("draw");
        self.r.set_u32(TARGET + 8, u32::MAX);
        self.r.set_u32(SOURCE + SPEED, 256);
        self.r.set_u32(SOURCE + MOTION + 4, 65536);
        self.r.set_u16(AMOUNT + MINE_LIFETIME, 11);
        self.r.set_u8(SOURCE + 24, 88);
        0x321f
    }
    fn select_camera(&self, _: Records<'_>, slot: u32) {
        assert_eq!(slot, u32::MAX);
        self.order.borrow_mut().push("camera");
        self.r.set_u32(VIEW, TARGET);
    }
}
impl Setup for Host<'_> {
    fn model(&self, r: Records<'_>, actor: Actor, model: u32) {
        self.order.borrow_mut().push("model");
        actor.shape().initialize(r, model, 0);
    }
    fn clip(&self, _: Records<'_>, clips: u32, state: u32) {
        assert_eq!((clips, state), (77, CHILD + 232));
        self.order.borrow_mut().push("clip");
        self.r.set_u32(SOURCE + 8, 0);
    }
    fn direction(&self, _: Vec3) -> Vec3 {
        self.order.borrow_mut().push("direction");
        [201, 65543, 65536]
    }
}

fn setup(f: impl FnOnce(Records<'_>, &Host<'_>, &mut Launch)) {
    fixture(0x480000, 0xa0000, |r| {
        r.set_u32(SOURCE + 8, 7);
        r.set_u32(SOURCE + PLAYER_DATA, PLAYER);
        r.set_u16(SOURCE + 20, 17);
        r.set_u8(SOURCE + 22, 18);
        r.set_u8(SOURCE + 23, 4);
        r.set_u8(SOURCE + 24, 5);
        r.set_u32(SOURCE + 36, 256);
        r.set_u8(PLAYER + CAMERA_ID, 255);
        r.set_u32(VIEW, PLAYER);
        r.set_u32(TARGET + 8, 42);
        r.set_u32(MODEL + 16, 77);
        r.set_u32(MODEL + 52, MODEL + 64);
        r.set_u16(MODEL + 64 + FIRST_RADIUS, (-7i16) as u16);
        r.set_u32(SLOT, SLOT + 4);
        r.set_u32(SLOT + 4, MODEL);
        r.set_u16(AMOUNT, 0x8123);
        r.set_u16(AMOUNT + 6, 32);
        r.set_u16(AMOUNT + MINE_LIFETIME, 64);
        r.set_u8(AMOUNT + 18, 7);
        r.set_u32(0x4a2b58, 0x480000);
        let host = Host {
            r,
            order: RefCell::default(),
        };
        let mut launch = Launch {
            source: SOURCE,
            descriptor: SLOT,
            amount: AMOUNT,
            flags: 0,
            origin: [3, 4, 5],
        };
        f(r, &host, &mut launch);
    });
}

#[test]
fn predicted_target_uses_the_earliest_half_step() {
    setup(|r, _, _| {
        let p = Prediction {
            origin: [10, 20, 30],
            point: [20, 40, 9],
            direction: [1024, 0, -1024],
            speed: 5,
            reach: 10000,
            motion: 7,
        };
        // A known reciprocal lets the test check the discrete intercept
        // independently of the shape of the game's reciprocal-root table.
        for index in 0..1024 {
            r.set_u16(0x480000 + index * 2, 0x8002);
        }
        let first = crate::geometry::normalize(r, [14, 20, -24]);
        let ninth = crate::geometry::normalize(r, [70, 20, -80]);
        assert_ne!(first, [0; 3]);
        assert_ne!(first, ninth);
        assert_eq!(lead(r, p), first);
        assert_eq!(lead(r, Prediction { speed: 0, ..p }), ninth);
        assert_eq!(
            lead(
                r,
                Prediction {
                    origin: [24, 40, 6],
                    ..p
                }
            ),
            [0; 3]
        );
    });
}

#[test]
fn owner_tags_are_captured_before_mine_jitter_but_speed_is_live() {
    setup(|r, host, l| {
        r.set_u8(SOURCE + 22, 1);
        assert_eq!(Source::capture(r, SOURCE, 0).number, 0x8011);
        r.set_u16(SOURCE + 20, 0x4011);
        assert_eq!(Source::capture(r, SOURCE, 0).number, 0xc011);
        r.set_u8(SOURCE + 22, class::PLAYER_PROXY);
        let p = prepare(
            r,
            host,
            l,
            Payload::Mine {
                velocity: None,
                absolute: false,
            },
        );
        assert_eq!((p.source.team, p.source.group, p.source.flags), (5, 4, 264));
        let (method, seed) = p.actor_seed();
        assert_eq!(
            (method, seed.kind, seed.health, seed.channel),
            (handler::MINE, class::MINE, 20000, 7)
        );
        assert_eq!(r.u8(SOURCE + 24), 88);
        initialize(r, host, Actor::at(CHILD).unwrap(), p);
        assert_eq!(r.u32(CHILD + 196), 95);
        assert_eq!(vector(r, CHILD + 160), [0, 65536, 0]);
        assert_eq!(host.order.take(), ["draw", "model"]);
        let p = prepare(r, host, l, Payload::Burst);
        assert_eq!(p.health, 1000);
        initialize(r, host, Actor::at(CHILD).unwrap(), p);
        assert_eq!(r.u32(CHILD + 196), 11);
        assert_eq!(host.order.take(), ["model"]);
    });
    for draw in 0..64 {
        assert_eq!(countdown(64, draw), 64 + (draw % 32) as i32);
        assert_eq!(countdown(-64, draw), -64 - (draw % 32) as i32);
    }
    assert_eq!(countdown(300, 31), 445);
    assert_eq!(countdown(-300, 31), -445);
}

#[test]
fn clip_and_spin_precede_tag_validation_and_the_direction_read() {
    for acceleration in [0, 1, u16::MAX] {
        setup(|r, host, l| {
            let guided = Guided {
                direction: [0; 3],
                target: TARGET,
                options: 55,
                operand: 1,
                subtype: 21,
                selector: 9,
                effect: 0,
            };
            let mut spec = Spec::load(r, l.amount);
            spec.acceleration = acceleration;
            // A unit side axis, with discarded low bits on both inputs,
            // distinguishes the model basis from a full-precision cross.
            r.set_u16(0x480000 + 2 * 256, (1024 << 5) | 10);
            let p = Projectile::companion(r, l.origin, SOURCE, 0, MODEL, spec, guided);
            let (method, seed) = p.actor_seed();
            assert_eq!((method, seed.kind), (handler::SHOT, class::SHOT));
            initialize(r, host, Actor::at(CHILD).unwrap(), p);
            assert_eq!(host.order.take(), ["model", "clip", "draw", "direction"]);
            assert_eq!(r.u16(CHILD + 28), 0x246);
            assert_eq!(r.u32(CHILD + 196), 0);
            assert_eq!(r.u32(CHILD + 192), u32::MAX);
            assert_eq!(r.u32(CHILD + 200), 0);
            assert_eq!(
                r.u32(CHILD + SPEED),
                if acceleration == 0 { 512 } else { 64 }
            );
            assert_eq!(vector(r, CHILD + MOTION), [201, 65543, 65536]);
            assert_eq!(vector(r, CHILD + 56), [-205, 65537, -65540]);
        });
    }
}

#[test]
fn shell_clearance_moves_the_muzzle_and_debris_restores_the_camera() {
    setup(|r, host, l| {
        let p = prepare(
            r,
            host,
            l,
            Payload::Split {
                target: TARGET,
                point: Some([10, 20, 30]),
                kind: 20,
                effect: 5,
            },
        );
        assert_eq!(l.origin, [3, 4 - 7 * 16, 5]);
        assert_eq!(p.origin, l.origin);
        let (method, seed) = p.actor_seed();
        assert_eq!(
            (method, seed.kind, seed.position),
            (handler::SPLIT, class::SPLIT, l.origin)
        );
        initialize(r, host, Actor::at(CHILD).unwrap(), p);
        assert_eq!(r.u32(CHILD + 184), 42);
        assert_eq!(r.u32(CHILD + 196), 7);
        let d = debris(r, host, MODEL, p.origin, Actor::at(SOURCE).unwrap());
        assert_eq!((d.source.flags, d.health, d.gravity), (9, 1, 0xa000));
        assert_eq!(r.u32(VIEW), PLAYER);
        assert_eq!(host.order.take(), ["model", "camera", "draw"]);
    });
}
