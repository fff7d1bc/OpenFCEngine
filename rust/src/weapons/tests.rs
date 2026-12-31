use super::{
    ammo::{self, Bank, Slot},
    *,
};
use crate::records::fixture;
use std::cell::RefCell;

const TABLE: u32 = 0x4c9678;
const PRIMARY: u32 = TABLE + 4;
const BOOST: u32 = TABLE + 36;
const PILOT: u32 = 0x490000;
const DATA: u32 = PILOT + 0x1000;
const OTHER: u32 = PILOT + 0x2000;
const GUN: Slot = Slot {
    player: DATA,
    index: 0,
};

fn equipped(test: impl FnOnce(Records<'_>, Actor)) {
    fixture(0x480000, 0xa0000, |r| {
        let actor = Actor::at(PILOT).unwrap();
        r.set_u32(PILOT + PLAYER_DATA, DATA);
        r.set_u32(PILOT + PROXY, OTHER);
        for instance in [PILOT + MODEL, OTHER + MODEL, DATA + 376, DATA + 376 + 76] {
            for (index, value) in [10, 20, 30].into_iter().enumerate() {
                r.set_u32(instance + 40 + 4 * index as u32, value);
            }
        }
        r.active().set_limit(10);
        r.set_u32(0x511f80, OTHER);
        r.set_u32(0x4a2b58, 0x480000);
        r.set_u8(TABLE, 42);
        r.set_u32(TABLE + 6 * 84, 1);
        for i in 0..3 {
            r.set_u8(DATA + 144 + i, 42);
        }
        r.set_u8(PRIMARY, 1);
        r.set_u8(PRIMARY + 6, 3);
        r.set_u16(PRIMARY + 2, 9);
        r.set_u8(BOOST, 1);
        r.set_u8(BOOST + 6, 2);
        r.set_u16(BOOST + 4, 1);
        r.set_u16(BOOST + 10, 37);
        r.set_u32(TABLE + 68, 1);
        r.set_u32(TABLE + 80, 2);
        assert!(ammo::load(r, actor, |_| panic!()).is_ok());
        test(r, actor);
    });
}

struct FireCallbacks<'a> {
    warning: &'a dyn Fn(),
    area: &'a dyn Fn(u32, Option<u32>) -> bool,
}

#[derive(Default)]
pub(super) struct Delivery<'a>(RefCell<Vec<&'static str>>, Option<FireCallbacks<'a>>);

impl Shots for Delivery<'_> {
    fn socket(&self, r: Records<'_>, instance: u32, slot: u32) -> Vec3 {
        crate::contacts::Shape::at(instance).socket(r, slot)
    }
    fn effect(&self, owner: u32, _: u8, _: Option<&[u32; 19]>, _: bool) -> u32 {
        self.0
            .borrow_mut()
            .push(if owner == PILOT { "flash" } else { "effect" });
        0
    }
    fn area(&self, _: Records<'_>, _: Actor, amount: u32, variant: Option<u32>) -> bool {
        self.0.borrow_mut().push("area");
        self.1
            .as_ref()
            .is_some_and(|hooks| (hooks.area)(amount, variant))
    }
    fn chain(&self, _: Records<'_>, _: area::ribbon::Shot) {
        self.0.borrow_mut().push("chain");
    }
    fn normalize(&self, r: Records<'_>, point: Vec3) -> Vec3 {
        crate::geometry::normalize(r, point)
    }
    fn lead(&self, _: Records<'_>, p: Prediction) -> Vec3 {
        assert_eq!(
            (p.origin, p.point, p.direction),
            ([10, 20, 30], [0; 3], [0; 3])
        );
        assert_eq!((p.speed, p.motion, p.reach), (0, 0, 0));
        [1, 2, 3]
    }
    fn arc(&self, _: Records<'_>, _: i32, _: Vec3, _: Vec3, _: i32) -> Vec3 {
        [9; 3]
    }
    fn launch(&self, r: Records<'_>, launch: &mut Launch, payload: Payload) -> u32 {
        assert_eq!(launch.origin, [10, 20, 30]);
        if launch.source == PILOT {
            return self.actor_shot(r, launch, payload);
        }
        let flags = r.u8(launch.amount - AMOUNT + ammo::FLAGS);
        assert_eq!(
            (launch.source, launch.flags, launch.descriptor),
            (
                OTHER,
                if flags & 1 != 0 { 0x80201 } else { 0x201 },
                TABLE + 68
            )
        );
        assert!(launch.amount == PRIMARY + AMOUNT || launch.amount == BOOST + AMOUNT);
        let tag = match payload {
            Payload::Moving {
                direction,
                target,
                kind,
                options,
                selector,
                operand,
                effect,
            } => {
                let request = u32::from(flags & 2 != 0) + 2 * u32::from(flags & 8 != 0);
                assert_eq!((options, selector, operand, effect), (request, 255, 0, 0));
                if kind == 2 {
                    assert_eq!(direction, [1, 2, 3]);
                }
                assert_eq!(target, if kind == 1 { 0 } else { OTHER });
                "moving"
            }
            Payload::Split {
                target,
                point,
                kind,
                effect,
            } => {
                assert_eq!((target, effect), (OTHER, 0));
                assert_eq!(point.is_some(), kind != 0);
                if point.is_none() { "timed" } else { "split" }
            }
            Payload::Burst => "burst",
            Payload::Mine { velocity, absolute } => {
                assert_eq!(velocity, absolute.then_some([9; 3]));
                if absolute { "arc" } else { "drop" }
            }
        };
        if launch.amount == BOOST + AMOUNT {
            r.set_u16(GUN.amount(Bank::Boost), 12);
            r.set_u16(BOOST + 10, 89);
            r.set_u32(GUN.cooldown(), 5);
        }
        self.0.borrow_mut().push(tag);
        0
    }
}
impl player::Controls for Delivery<'_> {
    fn latch(&self, _: Records<'_>, _: u32, _: u32) {}
    fn cycle(&self, _: Records<'_>, _: Actor) {
        self.0.borrow_mut().push("cycle");
    }
    fn sound(&self, event: u8, _: Actor) {
        if event == 14
            && let Some(hooks) = &self.1
        {
            self.0.borrow_mut().push("warning");
            (hooks.warning)();
        } else {
            self.0.borrow_mut().push("sound");
        }
    }
    fn special(&self, r: Records<'_>, actor: Actor, index: u32, kind: u8) {
        beam::special(r, self, actor, index, kind)
    }
}

#[test]
fn the_five_round_warning_can_replace_the_weapon_and_switch_banks() {
    const REPLACEMENT: u32 = TABLE + ammo::ROW_BYTES;
    for (charged, fired, after_warning, after_charge) in [
        (Bank::Primary, Bank::Boost, [11, 7], [4, 7]),
        (Bank::Boost, Bank::Primary, [11, 0], [11, 4]),
    ] {
        for accepted in [false, true] {
            equipped(|r, actor| {
                r.set_u16(GUN.amount(charged), 5);
                r.set_u8(charged.variant(TABLE), 10); // The old weapon would fire a beam.
                r.set_u32(ammo::COUNT, 2);
                r.set_u8(REPLACEMENT, 43);
                let variant = fired.variant(REPLACEMENT);
                r.set_u8(variant, 13);
                let interval = charged.variant(REPLACEMENT) + ammo::INTERVAL;
                let rounds = || [Bank::Primary, Bank::Boost].map(|bank| GUN.rounds(r, bank));
                let warning = || {
                    assert_eq!(GUN.rounds(r, charged), 5);
                    r.set_u8(DATA + 144, 43);
                    r.set_u16(GUN.amount(Bank::Primary), after_warning[0] as u16);
                    r.set_u16(GUN.amount(Bank::Boost), after_warning[1] as u16);
                };
                let area = |amount, definition| {
                    assert_eq!((amount, definition), (variant + AMOUNT, Some(variant)));
                    assert_eq!(rounds(), after_warning);
                    r.set_u16(interval, 23);
                    accepted
                };
                let host = Delivery(
                    RefCell::default(),
                    Some(FireCallbacks {
                        warning: &warning,
                        area: &area,
                    }),
                );
                player::trigger(r, &host, actor, 0);
                assert_eq!(host.0.take(), ["warning", "sound", "area"]);
                assert_eq!(
                    rounds(),
                    if accepted {
                        after_charge
                    } else {
                        after_warning
                    }
                );
                assert_eq!(r.u8(DATA + 147), if accepted { 2 } else { 3 });
                assert_eq!(r.u32(GUN.cooldown()), if accepted { 23 } else { 0 });
            });
        }
    }
}

#[test]
fn the_final_boost_uses_the_captured_count_and_live_timers() {
    equipped(|r, actor| {
        let host = Delivery::default();
        for _ in 0..2 {
            ammo::boost(r, GUN);
        }
        assert_eq!(r.u32(TABLE + 68), 2);
        r.active().set_limit(9);
        player::trigger(r, &host, actor, 0);
        assert_eq!(GUN.rounds(r, Bank::Boost), 1);
        assert!(host.0.borrow().is_empty());
        r.active().set_limit(10);
        r.set_u32(DATA + 48, 0x04000000);
        r.set_u32(DATA + 80, 2);
        player::fire(r, &host, actor);
        assert_eq!(&*host.0.borrow(), &["cycle", "sound", "moving"]);
        assert_eq!(GUN.rounds(r, Bank::Boost), 0);
        assert_eq!(
            (r.u32(TABLE + 68), r.u8(DATA + 147), r.u32(GUN.cooldown())),
            (1, 3, 94)
        );
    });
}

#[test]
fn all_player_actions_route_before_charging() {
    equipped(|r, actor| {
        let host = Delivery::default();
        for kind in 0..=u8::MAX {
            host.0.borrow_mut().clear();
            r.set_u32(DATA + TARGET, OTHER);
            r.set_u8(PRIMARY, kind);
            r.set_u16(GUN.amount(Bank::Primary), 8);
            player::trigger(r, &host, actor, 0);
            let expected: &[&str] = match kind {
                1..=3 | 18 | 19 | 21 => &["sound", "moving"],
                4 | 20 => &["sound", "split"],
                5 => &["sound", "burst"],
                6 => &["sound", "timed"],
                8 => &["sound", "drop"],
                9 => &["sound", "arc"],
                10 => &["repeat", "draw", "draw", "trace", "impact"],
                11 => &["repeat", "draw", "draw", "trace", "impact", "strand"],
                12 => &["repeat", "trace", "impact", "draw", "bolt"],
                14 => &["repeat", "draw", "draw", "trace", "point"],
                13 => &["sound", "area"],
                15 => &["sound", "flash"],
                17 => &["sound", "chain"],
                _ => &["sound"],
            };
            assert_eq!(host.0.borrow().as_slice(), expected, "kind {kind}");
            assert_eq!(GUN.rounds(r, Bank::Primary), if kind == 13 { 8 } else { 7 });
        }
    });
}

#[test]
fn signed_refill_wraps_before_the_limit_and_the_first_equal_id_wins() {
    equipped(|r, actor| {
        r.set_u8(TABLE + 84, 42);
        r.set_u32(TABLE + 6 * 84, 8);
        assert_eq!(ammo::definition(r, 42), Some(TABLE));
        r.set_u16(PRIMARY + 4, 32767);
        r.set_u16(GUN.amount(Bank::Primary), 32766);
        assert!(!ammo::refill(r, GUN, 2));
        assert_eq!(GUN.rounds(r, Bank::Primary), i16::MIN);
        assert!(!ammo::refill(r, GUN, -1));
        assert!(ammo::refill(r, GUN, 0));
        r.set_u8(DATA + 146, 13);
        let err = ammo::load(r, actor, |_| panic!()).err().unwrap();
        assert_eq!((err.side, err.id), (0, 13));
    });
}

#[test]
fn an_unknown_weapon_id_leaves_the_round_unspent() {
    equipped(|r, actor| {
        let host = Delivery::default();
        r.set_u8(DATA + 144, 0xff);
        r.set_u16(GUN.amount(Bank::Primary), 8);
        player::trigger(r, &host, actor, 0);
        assert!(host.0.borrow().is_empty());
        assert_eq!(GUN.rounds(r, Bank::Primary), 8);
        assert_eq!(r.u32(GUN.cooldown()), 0);
    });
}

const WEAPON: u32 = DATA + 0x800;
const CONFIG: u32 = WEAPON + 64;
impl actor::Events for Delivery<'_> {
    fn sound_at(&self, s: u8, _: u32, _: u32) {
        assert_eq!(s, 11);
        self.0.borrow_mut().push("sound");
    }
    fn blocked(&self, _: Records<'_>, _: Vec3, _: Vec3) -> bool {
        self.0.borrow_mut().push("check");
        false
    }
    fn bolt(&self, _: Records<'_>, _: Vec3, _: Vec3) {
        self.0.borrow_mut().push("bolt");
    }
}

impl beam::Host for Delivery<'_> {
    fn draw(&self) -> u32 {
        self.0.borrow_mut().push("draw");
        60
    }
    fn wall(&self, _: Records<'_>, _: Vec3, _: Vec3) -> Option<Vec3> {
        self.0.borrow_mut().push("wall");
        None
    }
    fn impact(&self, _: Records<'_>, _: u32, _: Actor, _: area::Impact) {
        self.0.borrow_mut().push("impact");
    }
    fn fixed(&self, _: Records<'_>, _: Vec3, _: u16) -> u32 {
        0
    }
    fn attached(&self, _: Records<'_>, _: Actor, _: u16) -> u32 {
        panic!()
    }
    fn strand(&self, _: Records<'_>, _: u32, _: u32, _: beam::Style) {
        self.0.borrow_mut().push("strand");
    }
    fn point(&self, _: Records<'_>, _: area::ribbon::Shot) {
        self.0.borrow_mut().push("point");
    }
}

impl Delivery<'_> {
    fn actor_shot(&self, r: Records<'_>, launch: &Launch, payload: Payload) -> u32 {
        assert_eq!(
            (launch.amount, launch.flags, launch.descriptor),
            (CONFIG + 12, 1, CONFIG + 32)
        );
        let action = match payload {
            Payload::Moving {
                direction,
                target,
                kind,
                options,
                selector,
                operand,
                effect,
            } => {
                assert_eq!((options, selector, operand, effect), (3, 2, 0xffff, 25));
                assert_eq!(
                    target,
                    if matches!(kind, 3 | 18 | 19 | 21) {
                        OTHER
                    } else {
                        0
                    }
                );
                if kind == 2 {
                    assert_eq!(direction, [1, 2, 3]);
                }
                if kind == 7 {
                    assert_eq!(direction, [100, 0, 0]);
                }
                if !matches!(kind, 1..=3 | 7 | 18 | 19 | 21) {
                    assert_eq!(direction, [0; 3]);
                }
                "moving"
            }
            Payload::Split {
                target,
                point,
                kind,
                effect,
            } => {
                assert_eq!(target, OTHER);
                if kind == 0 {
                    assert_eq!((point, effect), (None, 0));
                    "timed"
                } else {
                    assert_eq!((point, effect), (Some([0; 3]), 25));
                    "split"
                }
            }
            Payload::Burst => "burst",
            Payload::Mine { velocity, absolute } => {
                if absolute {
                    assert_eq!(velocity, Some([9; 3]));
                    "arc"
                } else if velocity.is_some() {
                    "mine"
                } else {
                    "drop"
                }
            }
        };
        // Creation can replace the live supply before dispatch commits.
        r.set_u16(WEAPON + cadence::CHARGES, 7);
        self.0.borrow_mut().push(action);
        0
    }
}

#[test]
fn actor_probes_play_sound_but_only_commits_spend_or_create() {
    equipped(|r, actor| {
        let host = Delivery::default();
        r.set_u32(WEAPON, CONFIG);
        r.set_u32(WEAPON + cadence::TARGET, OTHER);
        r.set_u16(WEAPON + cadence::FLAGS, 0x3000);
        r.set_u8(WEAPON + cadence::FIELD, 2);
        r.set_u16(WEAPON + cadence::VALUE, 0xffff);
        r.set_u32(PILOT + 68, 100);
        r.set_u8(CONFIG + SOURCE_EFFECT, 25);
        r.set_u8(CONFIG + 26, 26);
        r.set_u8(CONFIG + SOUND, 11);
        for kind in 0..=u8::MAX {
            r.set_u8(CONFIG + 1, kind);
            r.set_u16(WEAPON + cadence::CHARGES, 2);
            r.set_u8(WEAPON + cadence::PENDING, 1);
            let dispatch: &[&str] = match kind {
                4 | 20 => &["split", "effect", "sound"],
                5 => &["burst", "effect", "sound"],
                6 => &["timed", "effect", "sound"],
                8 => &["mine", "effect", "sound"],
                9 => &["arc", "effect", "sound"],
                10 => &[
                    "draw", "draw", "wall", "impact", "effect", "effect", "effect", "sound",
                ],
                11 => &[
                    "draw", "draw", "wall", "impact", "strand", "effect", "effect", "sound",
                ],
                12 => &["wall", "impact", "bolt", "effect", "sound"],
                13 => &["area", "sound"],
                14 => &["point", "sound"],
                17 => &["chain", "sound"],
                _ => &["check", "moving", "effect", "sound"],
            };
            assert_eq!(actor::fire(r, &host, WEAPON, actor, 0, false), 1);
            let probe: &[&str] = if dispatch[0] == "check" {
                &["check", "sound"]
            } else {
                &["sound"]
            };
            assert_eq!(host.0.take(), probe);
            assert_eq!(
                (
                    r.u16(WEAPON + cadence::CHARGES),
                    r.u8(WEAPON + cadence::PENDING)
                ),
                (2, 1)
            );
            assert_eq!(actor::fire(r, &host, WEAPON, actor, 0, true), 1);
            assert_eq!(host.0.take(), dispatch, "kind {kind}");
            assert_eq!(
                r.u16(WEAPON + cadence::CHARGES),
                if matches!(kind, 10..=14 | 17) { 1 } else { 6 }
            );
            assert_eq!(r.u8(WEAPON + cadence::PENDING), 0);
        }
        r.set_u8(CONFIG + 1, 8);
        r.set_u32(PILOT + SPEED, 1);
        assert_eq!(actor::fire(r, &host, WEAPON, actor, 0, true), 1);
        assert_eq!(host.0.take(), ["drop", "effect", "sound"]);
    });
}

#[test]
fn charge_covers_all_positive_counts_and_every_burst_boundary() {
    equipped(|r, actor| {
        let host = Delivery::default();
        for flags in 0..=u8::MAX {
            r.set_u8(PRIMARY + ammo::FLAGS, flags);
            r.set_u16(GUN.amount(Bank::Primary), 8);
            player::trigger(r, &host, actor, 0);
            assert!(host.0.take().contains(&"moving"));
        }
        r.set_u16(PRIMARY + 8, 17);
        r.set_u16(PRIMARY + 10, 9);
        for before in 0..=u8::MAX {
            r.set_u8(DATA + 147, before);
            r.set_u32(GUN.cooldown(), 0);
            r.set_u16(GUN.amount(Bank::Primary), 3);
            GUN.prepare_shot(r).unwrap().deliver(r, |_| true);
            let remaining = if before == 1 {
                3
            } else {
                before.wrapping_sub(1)
            };
            assert_eq!(r.u8(DATA + 147), remaining);
            assert_eq!(r.u32(GUN.cooldown()), if before == 1 { 17 } else { 9 });
        }
        for bank in [Bank::Primary, Bank::Boost] {
            for alternate in [false, true] {
                r.set_u8(OVERRIDE, alternate.into());
                for count in 1..=i16::MAX {
                    r.set_u32(TABLE + 68, 1);
                    r.set_u32(TABLE + 80, 2);
                    r.set_u16(GUN.amount(bank), count as u16);
                    GUN.prepare_shot(r).unwrap().deliver(r, |variant| {
                        assert_eq!(variant, bank.variant(TABLE));
                        true
                    });
                    let left = if alternate && count % 2 == 0 {
                        count + 1
                    } else {
                        count - 1
                    };
                    assert_eq!(GUN.rounds(r, bank), left);
                    assert_eq!(
                        r.u32(TABLE + 68),
                        if bank == Bank::Boost && left == 0 {
                            2
                        } else {
                            1
                        }
                    );
                }
            }
        }
        for (start, amount, full, after) in [
            (145, -1, true, 145),
            (144, -1, false, 145),
            (144, 0, false, 144),
            (144, 1, false, 145),
            (144, 2, false, 145),
        ] {
            r.set_u16(PRIMARY + 4, 145);
            r.set_u16(GUN.amount(Bank::Primary), start);
            assert_eq!(ammo::refill(r, GUN, amount), full);
            assert_eq!(GUN.rounds(r, Bank::Primary), after);
        }
        r.set_u32(OTHER + 8, 2);
        r.set_u16(PRIMARY + 4, 30000);
        r.set_u16(GUN.amount(Bank::Primary), 30000);
        assert!(!ammo::refill(r, GUN, -1));
        assert_eq!(GUN.rounds(r, Bank::Primary), -20536);
    });
}

impl beam::Player for Delivery<'_> {
    fn repeat(&self, _: Actor, _: u8) {
        self.0.borrow_mut().push("repeat");
    }
    fn player_wall(&self, _: Records<'_>, _: Vec3, _: Vec3) -> Option<Vec3> {
        self.0.borrow_mut().push("trace");
        None
    }
    fn blast(&self, _: Records<'_>, _: crate::damage::area::Blast, _: impl Fn() -> Vec3) {
        panic!()
    }
    fn player_bolt(&self, _: Records<'_>, _: u32, _: u32, _: u32, _: Vec3, _: Vec3) {
        self.0.borrow_mut().push("bolt");
    }
}

#[test]
fn seat_supply_is_sampled_once_at_load_and_again_at_refill() {
    equipped(|r, actor| {
        // A reserve callback switches player two to Easy during the first
        // slot. All six starting counts use the earlier Normal setting.
        r.set_u32(OTHER + 8, 0);
        r.set_u32(OTHER + 152, 1);
        r.set_u8(DATA + PLAYER_INDEX, 1);
        r.set_u8(PRIMARY, 13);
        r.set_u16(PRIMARY + 4, 9);
        r.set_u16(BOOST + 2, (-7_i16) as u16);
        let mut reservations = Vec::new();
        assert!(
            ammo::load(r, actor, |slot| {
                reservations.push(slot);
                r.set_u32(OTHER + 152, 2);
            })
            .is_ok()
        );
        assert_eq!(reservations, [0, 1, 2]);
        for index in 0..3 {
            let slot = Slot {
                player: DATA,
                index,
            };
            assert_eq!(slot.rounds(r, Bank::Primary), 11);
            assert_eq!(slot.rounds(r, Bank::Boost), -9);
        }
        assert!(!ammo::refill(r, GUN, -1));
        assert_eq!(GUN.rounds(r, Bank::Primary), 13);

        // A nonzero slot chooses the second option even when its signed
        // interpretation would hide the HUD's opponent badge.
        for (seat, option, expected) in [(0, 3, 9), (1, 3, 9999), (255, 2, 13), (2, 0x101, 9)] {
            r.set_u8(DATA + PLAYER_INDEX, seat);
            r.set_u32(OTHER + 152, option);
            assert!(ammo::load(r, actor, |_| {}).is_ok());
            assert_eq!(GUN.rounds(r, Bank::Primary), expected);
        }
    });
}

#[test]
fn limited_loadout_stops_at_the_first_missing_weapon() {
    equipped(|r, actor| {
        r.set_u8(DATA + PLAYER_INDEX, 1);
        r.set_u8(DATA + 145, 21);
        r.set_u16(PRIMARY + 2, 40);
        r.set_u32(DATA + TARGET, OTHER);
        let missing = ammo::load(r, actor, |_| panic!()).unwrap_err();
        assert_eq!((missing.side, missing.id), (1, 21));
        let rounds = [0, 1, 2].map(|index| {
            Slot {
                player: DATA,
                index,
            }
            .rounds(r, Bank::Primary)
        });
        assert_eq!(rounds, [40, 9, 9]);
        assert_eq!(r.u32(DATA + TARGET), OTHER);
    });
}
