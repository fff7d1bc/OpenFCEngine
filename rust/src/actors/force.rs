//! Class 31. Fields move along their route even when disabled. An enabled
//! interval contributes a smoothed displacement to each pilot's next move.
use super::{Actor, active::Limits, messages};
use crate::actors::fields::{CHANNEL as SOUND, POSITION, VOICE};
use crate::actors::pilots::{BLEND, BLOCK as PLAYER};
use crate::{
    contacts::{CENTER, store_vector, vector},
    geometry::{Vec3, folded_length, product, smooth},
    records::Records,
};
use core::array::from_fn;

use crate::actors::PLAYER_COUNT;
const PENDING: u32 = 224;
use crate::actors::storage::CHANNEL_ACTIVE;

const ROUTE: u32 = 160;
const HISTORY: u32 = 284;
const RADIUS: u32 = 308;
const GAIN: u32 = 310;
const ON_TIME: u32 = 312;
const OFF_TIME: u32 = 314;
const CURVE: u32 = 316;
const SHAPE: u32 = 317;
const TIMER: u32 = 318;
const FLAGS: u32 = 320;
const CHANNEL: u32 = 321;
const SCALE: u32 = 324;
pub const SIZE: u32 = 328;

const ENABLED: u8 = 1;
const INCLUDE_Y: u8 = 2;
const HOVER_ONLY: u8 = 4;
const ALTERNATE: u8 = 64;
const ON: u8 = 128;
const ACTIVE: u8 = ENABLED | ON;
const UNIT: i32 = 65536;

fn signed(r: Records<'_>, key: u32) -> i32 {
    i32::from(r.u16(key) as i16)
}

fn clear(r: Records<'_>, field: u32, reset_z: bool) {
    for slot in 0..2 {
        let key = field + HISTORY + 12 * slot;
        r.set_u32(key, 0);
        r.set_u32(key + 4, 0);
        if reset_z {
            r.set_u32(key + 8, 0);
        }
    }
}

pub fn initialize(
    r: Records<'_>,
    actor: Actor,
    definition: u32,
    graph: impl Fn() -> u32,
    floor: impl Fn(Vec3) -> i32,
    start: impl FnOnce(u32, u32, u32),
) {
    const CONFIG: u32 = 36;
    const HEIGHT: u32 = CONFIG + 4;
    let field = actor.key();
    let ground = || floor(vector(r, field + POSITION)) as u32;
    let y = ground();
    r.set_u32(actor.shape().key() + CENTER + 4, y);
    r.set_u32(field + POSITION + 4, y);
    start(definition + CONFIG, field + ROUTE, graph());
    actor.set_flags(r, actor.flags(r) & 0x7fff_ffff);
    // Route initialization can replace the references in a live order.
    if graph() == 0 {
        let y = ground();
        let lift = signed(r, definition + HEIGHT) << 4;
        r.set_u32(field + POSITION + 4, y.wrapping_add_signed(lift));
    }
    r.set_u16(field + RADIUS, r.u16(definition + 56));
    // Descriptor rates truncate toward zero before halfword storage.
    let gain = signed(r, definition + 58) * 256 / 300;
    r.set_u16(field + GAIN, gain as u16);
    for half in [0, 2] {
        let duration = signed(r, definition + 60 + half) * 300 / 256;
        r.set_u16(field + ON_TIME + half, duration as u16);
    }
    r.set_u8(field + CURVE, r.u8(definition + 64));
    r.set_u8(field + SHAPE, r.u8(definition + 65));
    let on = r.u16(field + ON_TIME);
    r.set_u16(field + TIMER, on);
    let mut flags = r.u8(definition + 66) | ON;
    if on != 0 && r.u16(field + OFF_TIME) != 0 {
        flags |= ALTERNATE;
    }
    r.set_u8(field + FLAGS, flags);
    clear(r, field, true);
    let radius = signed(r, field + RADIUS);
    r.set_u8(field + CHANNEL, r.u8(field + SOUND));
    r.set_u8(field + SOUND, 0);
    let scale = 0x1000_0000i32.checked_div(radius).unwrap_or(0);
    r.set_u32(field + SCALE, scale as u32);
}

fn commands(r: Records<'_>, actor: Actor) {
    let field = actor.key();
    messages::consume(r, actor, |message| {
        if message.command != 110 {
            return false;
        }
        let mut flags = r.u8(field + FLAGS) & !ENABLED;
        if message.value(r) != 0 {
            flags |= ENABLED;
        }
        r.set_u8(field + FLAGS, flags);
        // Even a repeated command resets X and Y. Z survives.
        clear(r, field, false);
        true
    });
}

fn advance(r: Records<'_>, field: u32, elapsed: u32) -> u8 {
    let mut flags = r.u8(field + FLAGS);
    if flags & ALTERNATE != 0 {
        let mut left = r.u16(field + TIMER).wrapping_sub(elapsed as u16);
        // Zero belongs to the old interval. Discard all overrun.
        if (left as i16) < 0 {
            flags ^= ON;
            r.set_u8(field + FLAGS, flags);
            left = r.u16(field + if flags & ON != 0 { ON_TIME } else { OFF_TIME });
            if flags & ON != 0 {
                clear(r, field, true);
            }
        }
        r.set_u16(field + TIMER, left);
    }
    flags
}

fn radial(offset: Vec3, gain: i32) -> (i32, Vec3) {
    let [x, y, z] = offset;
    let length = folded_length([x, y, z]);
    let direction = if length <= 3 {
        // At the origin a repelling field pushes on an X/Y diagonal.
        if gain <= 0 { [UNIT, UNIT, 0] } else { [0; 3] }
    } else {
        let scale = (0x8000_0000u32 / ((length as u32) >> 1)) as i32;
        offset.map(|v| product(scale, v))
    };
    (length, direction)
}

fn impulse(r: Records<'_>, field: u32, elapsed: u32, offset: Vec3) -> Vec3 {
    let radius = signed(r, field + RADIUS);
    let gain = signed(r, field + GAIN);
    let (distance, direction) = match r.u8(field + SHAPE) {
        1 => radial(offset, gain),
        shape @ (2 | 3) => {
            let axis = if shape == 3 { 0 } else { 2 };
            if offset[2 - axis].wrapping_abs() >> 4 > radius {
                return [0; 3];
            }
            let mut direction = [0; 3];
            direction[axis] = if offset[axis] > 0 { UNIT } else { -UNIT };
            (offset[axis].wrapping_abs(), direction)
        }
        _ => return [0; 3],
    };
    if distance >> 4 > radius {
        return [0; 3];
    }
    let fraction = product(r.u32(field + SCALE) as i32, distance);
    let weight = match r.u8(field + CURVE) {
        0 => UNIT,
        1 => UNIT.wrapping_sub(fraction),
        2 => {
            let left = UNIT.wrapping_sub(fraction);
            product(left, left)
        }
        3 => fraction,
        4 => product(fraction, fraction),
        _ => return [0; 3],
    };
    let strength = product(gain, weight).wrapping_mul(elapsed as i32) >> 4;
    direction.map(|v| product(v, strength))
}

fn bounded(value: i32, limit: i32) -> i32 {
    if value.wrapping_abs() > limit.wrapping_abs() {
        // The limit replaces even a negative value, including its sign.
        limit
    } else {
        value
    }
}

fn apply(r: Records<'_>, field: u32, elapsed: u32, flags: u8, release: Limits) {
    let count = r.u32(PLAYER_COUNT);
    if count > 2 {
        return;
    }
    // Both pilots inherit the last qualifying separation in this pass.
    // Before the first, horizontal limits come from earlier active actors.
    let mut separation = None;
    for slot in (0..count).rev() {
        let body = r.player_key(slot);
        if body == 0 {
            continue;
        }
        let player = r.u32(body + PLAYER);
        let request = if flags & HOVER_ONLY == 0 || r.u32(player + BLEND) == UNIT as u32 {
            let from = vector(r, body + POSITION);
            let to = vector(r, field + POSITION);
            let mut offset = from_fn(|i| to[i].wrapping_sub(from[i]));
            if flags & INCLUDE_Y == 0 {
                offset[1] = 0;
            }
            separation = Some(offset);
            impulse(r, field, elapsed, offset)
        } else {
            [0; 3]
        };
        let history = field + HISTORY + 12 * slot;
        let mut next = smooth(vector(r, history), request);
        if signed(r, field + GAIN) > 0 {
            if let Some(offset) = separation {
                next = from_fn(|i| bounded(next[i], offset[i]));
            } else {
                for (i, limit) in [0, 2].into_iter().zip(release.horizontal(elapsed)) {
                    if let Some(value) = limit {
                        next[i] = bounded(next[i], value);
                    }
                }
            }
        }
        store_vector(r, history, next);
        for (i, value) in next.into_iter().enumerate() {
            if i != 1 || flags & INCLUDE_Y != 0 {
                let key = player + PENDING + 4 * i as u32;
                r.set_u32(key, r.u32(key).wrapping_add_signed(value));
            }
        }
    }
}

pub fn tick(
    r: Records<'_>,
    actor: Actor,
    elapsed: u32,
    limits: Limits,
    stop: impl FnOnce(i8),
    advance_route: impl FnOnce(u32) -> bool,
) {
    let field = actor.key();
    commands(r, actor);
    let flags = advance(r, field, elapsed);
    let channel = r.u8(field + CHANNEL);
    if flags & ACTIVE == ACTIVE {
        r.set_u8(field + SOUND, channel);
        apply(r, field, elapsed, flags, limits);
    } else if channel != 0 && actor.flags(r) & CHANNEL_ACTIVE != 0 {
        stop(r.u8(field + VOICE) as i8);
        r.set_u8(field + SOUND, 0);
        actor.set_flags(r, actor.flags(r) & !CHANNEL_ACTIVE);
    }
    let route = field + ROUTE;
    if r.u32(route) != 0 && advance_route(route) {
        actor.refresh_center(r);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    const FIELD: u32 = 0x510000;

    #[test]
    fn curves_at_a_quarter_radius_and_origin_repulsion() {
        fixture(FIELD, SIZE as usize, |r| {
            r.set_u16(FIELD + RADIUS, 16);
            r.set_u16(FIELD + GAIN, 256);
            r.set_u32(FIELD + SCALE, 0x0100_0000);
            r.set_u8(FIELD + SHAPE, 1);
            for (curve, x) in [256, 192, 144, 64, 16, 0].into_iter().enumerate() {
                r.set_u8(FIELD + CURVE, curve as u8);
                assert_eq!(impulse(r, FIELD, 16, [64, 0, 0]), [x, 0, 0]);
            }
            assert_eq!(radial([3, 0, 0], -1), (3, [UNIT, UNIT, 0]));
            assert_eq!(radial([3, 0, 0], 1), (3, [0; 3]));
            assert_eq!(bounded(-8, 8), -8);
            assert_eq!(bounded(-9, 8), 8);
        });
    }

    #[test]
    fn a_replaced_route_changes_the_second_floor_query() {
        fixture(FIELD, 8192, |r| {
            let actor = Actor::at(FIELD).unwrap();
            let def = FIELD + 512;
            let bundle = FIELD + 768;
            r.set_u32(bundle, 67);
            r.set_u16(def + 40, (-2i16) as u16);
            r.set_u16(def + 58, (-299i16) as u16);
            r.set_u16(def + 60, (-255i16) as u16);
            r.set_u8(FIELD + SOUND, 7);
            initialize(
                r,
                actor,
                def,
                || r.u32(bundle),
                |[x, _, _]| 40 + x,
                |cfg, route, graph| {
                    assert_eq!((cfg, route, graph), (def + 36, FIELD + ROUTE, 67));
                    assert_eq!(r.u32(FIELD + POSITION + 4), 40);
                    r.set_u32(FIELD + POSITION, 5);
                    r.set_u32(bundle, 0);
                },
            );
            assert_eq!(r.u32(FIELD + POSITION + 4), 13);
            assert_eq!(actor.shape().center(r), [0, 40, 0]);
            assert_eq!(signed(r, FIELD + GAIN), -255);
            assert_eq!(signed(r, FIELD + TIMER), -298);
            assert_eq!(r.u8(FIELD + SOUND), 0);
            assert_eq!(r.u8(FIELD + CHANNEL), 7);
            r.set_u16(messages::slot(actor, 0), 110 | 256);
            tick(r, actor, 8, Limits::default(), |_| panic!(), |_| panic!());
            assert_eq!(r.u8(FIELD + SOUND), 7);
        });
    }
}
