//! A trigger can be held, blocked, delivered or used to detonate peers.
//! Only a delivered request pays its sampled cost.
use super::{
    ammo::{self, Bank, Slot},
    projectile::layout::mine,
    *,
};
use crate::actors::{
    class::MINE,
    fields,
    pilots::{ACTIONS, MAP_OPEN, buttons},
};

const HEAVY: u32 = 1;
const SPECIAL: u32 = 2;
const HEAVY_TIMER: u32 = 372;
pub(super) const PLAYER_MODEL: u32 = 376;
pub(super) const MODEL_BYTES: u32 = 76;

pub trait Controls: Shots {
    fn latch(&self, r: Records<'_>, actions: u32, key: u32);
    fn cycle(&self, r: Records<'_>, actor: Actor);
    fn sound(&self, event: u8, actor: Actor);
    fn special(&self, r: Records<'_>, actor: Actor, slot: u32, effect: u8);
}

fn muzzle(
    r: Records<'_>,
    host: &impl Controls,
    actor: Actor,
    slot: Slot,
    variant: u32,
    child: u32,
    side: u32,
) {
    if let Some(child) = Actor::at(child)
        && r.u8(variant + ammo::FLAGS) & 4 != 0
    {
        r.set_u32(slot.player + PENDING, child.key());
        r.set_u32(slot.player + GENERATION, child.id(r));
    }
    let position = host.socket(r, r.u32(actor.key() + PROXY) + MODEL, side);
    let effect = r.u8(variant + SOURCE_EFFECT);
    if effect == 0 {
        return;
    }
    if child != 0 {
        host.effect(child, effect, None, true);
    } else {
        let mut data = placement(position, 100);
        data[17] = slot.player + PLAYER_MODEL + side * MODEL_BYTES;
        host.effect(0, effect, Some(&data), true);
    }
}

fn request(r: Records<'_>, host: &impl Controls, actor: Actor, index: u32) -> bool {
    if !room(r) {
        return false;
    }
    let slot = Slot::of(r, actor, index);
    let player = slot.player;
    let side = u32::from(slot.parity(r));
    let model = player + PLAYER_MODEL + side * MODEL_BYTES;
    let origin = host.socket(r, model, 0);
    let Some(weapon) = slot.weapon(r) else {
        return false;
    };
    if index == HEAVY {
        r.set_u16(player + HEAVY_TIMER + 2 * side, 132);
    }

    // The target center precedes the sound. Prediction sees the current
    // motion, and the request reads the target once more after prediction.
    let target = Actor::at(r.u32(player + TARGET));
    let point = match target {
        Some(target) => target.shape().center(r),
        None => {
            let facing = vector(r, actor.key() + FACING);
            core::array::from_fn(|i| origin[i].wrapping_add(facing[i]))
        }
    };
    let variant = Bank::ready(slot.rounds(r, Bank::Boost)).variant(weapon);
    let mut kind = r.u8(variant);
    host.sound(r.u8(variant + SOUND), actor);
    if kind == 2 && r.u32(player + TARGET) == 0 {
        kind = 1;
    }
    let direction = if matches!(kind, 1 | 9) || follows_target(kind) {
        host.normalize(
            r,
            core::array::from_fn(|i| point[i].wrapping_sub(origin[i])),
        )
    } else {
        [0; 3]
    };
    let flags = if r.u8(variant + ammo::FLAGS) & 1 != 0 {
        0x80201
    } else {
        0x201
    };
    let amount = variant + AMOUNT;
    let payload = match kind {
        1..=3 | 18 | 19 | 21 => {
            let (direction, target, effect) = if kind == 2 {
                let key = r.u32(player + TARGET);
                let motion = r.u32(key + SPEED) as i32;
                let reach = world(r.u16(variant + REACH));
                // Player prediction takes the rate in unscaled units.
                let speed = i32::from(r.u16(variant + RATE) as i16);
                let predicted = host.lead(
                    r,
                    Prediction {
                        origin,
                        point,
                        direction: vector(r, key + MOTION),
                        motion,
                        speed,
                        reach,
                    },
                );
                (predicted, r.u32(player + TARGET), 0)
            } else {
                let key = if follows_target(kind) {
                    r.u32(player + TARGET)
                } else {
                    0
                };
                (direction, key, r.u8(variant + SOURCE_EFFECT))
            };
            let options = r.u8(variant + ammo::FLAGS);
            Payload::Moving {
                direction,
                target,
                kind,
                options: u32::from(((options & 2) >> 1) | ((options & 8) >> 2)),
                selector: 255,
                operand: 0,
                effect,
            }
        }
        4 | 20 => Payload::Split {
            target: r.u32(player + TARGET),
            point: Some(point),
            kind,
            effect: r.u8(variant + SOURCE_EFFECT),
        },
        5 => Payload::Burst,
        6 => Payload::Split {
            target: r.u32(player + TARGET),
            point: None,
            kind: 0,
            effect: 0,
        },
        8 => Payload::Mine {
            velocity: None,
            absolute: false,
        },
        9 => {
            let gravity = world(r.u16(variant + REACH));
            let rate = world(r.u16(variant + RATE));
            Payload::Mine {
                velocity: Some(host.arc(r, rate, origin, point, gravity)),
                absolute: true,
            }
        }
        13 => return host.area(r, actor, amount, Some(variant)),
        15 => {
            impact::flash(r, host, actor, amount);
            return true;
        }
        17 => {
            let live = r.u32(actor.key() + PLAYER_DATA);
            host.chain(
                r,
                area::ribbon::Shot {
                    source: actor.key(),
                    parent: actor.key(),
                    target: r.u32(live + TARGET),
                    model,
                    socket: 0,
                    amount,
                },
            );
            return true;
        }
        _ => {
            muzzle(r, host, actor, slot, variant, 0, side);
            return true;
        }
    };
    let mut launch = Launch {
        source: r.u32(actor.key() + PROXY),
        origin,
        amount,
        descriptor: weapon + ammo::DESCRIPTOR,
        flags,
    };
    let child = host.launch(r, &mut launch, payload);
    muzzle(r, host, actor, slot, variant, child, side);
    true
}

fn detonate(r: Records<'_>, player: u32) -> bool {
    let Some(pending) = Actor::at(r.u32(player + PENDING)) else {
        return false;
    };
    if pending.id(r) != r.u32(player + GENERATION) {
        r.set_u32(player + PENDING, 0);
        return false;
    }
    let number = pending.number(r);
    let kind = pending.class(r);
    for peer in actors::roster(r) {
        if peer.id(r) != 0 && peer.number(r) == number && peer.class(r) == kind {
            if kind == MINE {
                r.set_u32(peer.key() + mine::REMAINING, 0);
            } else {
                r.set_u16(peer.key() + fields::HEALTH, u16::MAX);
            }
        }
    }
    r.set_u32(player + PENDING, 0);
    true
}

pub fn trigger(r: Records<'_>, host: &impl Controls, actor: Actor, index: u32) {
    if index > SPECIAL {
        return;
    }
    let slot = Slot::of(r, actor, index);
    if index == SPECIAL && detonate(r, slot.player) {
        return;
    }
    if r.u32(slot.cooldown()) as i32 > 0 {
        return;
    }
    let boost = slot.rounds(r, Bank::Boost);
    let bank = Bank::ready(boost);
    let count = if bank == Bank::Boost {
        boost
    } else {
        slot.rounds(r, bank)
    };
    if count <= 0 {
        host.sound(13, actor);
        return;
    }
    if count == 5 {
        host.sound(14, actor);
    }
    let Some(weapon) = slot.weapon(r) else {
        return;
    };
    let variant = bank.variant(weapon);
    if matches!(r.u8(variant), 10..=12 | 14) {
        host.special(r, actor, index, r.u8(variant + 31));
    } else if !request(r, host, actor, index) {
        return;
    }
    ammo::charge(r, slot, weapon, bank, count);
}

pub fn fire(r: Records<'_>, host: &impl Controls, actor: Actor) {
    let player = r.u32(actor.key() + PLAYER_DATA);
    if r.u8(player + MAP_OPEN) != 0 {
        return;
    }
    // Only the gun and heavy buttons use the first sample. Latch callbacks
    // can change the action word before the next button is examined.
    let actions = r.u32(player + ACTIONS);
    host.latch(r, actions, buttons::USE.address(player));
    host.latch(r, r.u32(player + ACTIONS), buttons::TARGET.address(player));
    host.latch(r, r.u32(player + ACTIONS), buttons::SPECIAL.address(player));
    if buttons::TARGET.pressed(r, player) {
        host.cycle(r, actor);
    }
    if actions & crate::input::Actions::GUN != 0 {
        trigger(r, host, actor, 0);
    }
    if actions & crate::input::Actions::HEAVY != 0 {
        trigger(r, host, actor, HEAVY);
    }
    if buttons::SPECIAL.state(r, player) == u32::from(r.u8(player + WEAPON_LATCH)) {
        trigger(r, host, actor, SPECIAL);
    }
}
