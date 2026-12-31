//! Components fire before turning. A loss script can replace the target
//! and change the tracking mode in the same tick.
use super::*;
use crate::actors::fields;
use crate::{
    actors::{messages, wreckage::Tick},
    geometry::folded_length,
    targeting::search::Query,
};

fn commands(r: Records<'_>, body: Actor, host: &impl aiming::Events) {
    let a = body.key();
    messages::consume(r, body, |message| {
        let code = message.command;
        let value = message.value(r);
        match code {
            41..=44 => {
                r.set_u8(a + FIELD, code - 40);
                r.set_u16(a + VALUE, value.into());
            }
            45 => {
                let flags = r.u8(a + FLAGS);
                r.set_u8(
                    a + FLAGS,
                    if value == 0 {
                        flags | INHIBITED
                    } else {
                        flags & !INHIBITED
                    },
                );
            }
            46 => {
                let slot = u32::from(value);
                if body.class(r) == MULTI_MODEL && slot < MODEL_COUNT {
                    let model = r.u32(a + MODELS + slot * 4);
                    body.shape().bind(r, model, body.flags(r));
                }
            }
            _ => return false,
        }
        host.compacting(body, message.index);
        true
    });
}

fn range(r: Records<'_>, a: u32) -> i32 {
    signed(r, a + RANGE) << 4
}

/// An independent search fires at zero. The cadence clock waits until
/// its countdown is strictly negative.
fn scan(r: Records<'_>, body: Actor, elapsed: u32, field: u8, host: &impl aiming::Events) {
    let a = body.key();
    let remaining = r.u16(a + COUNTDOWN).wrapping_sub(elapsed as u16);
    r.set_u16(a + COUNTDOWN, remaining);
    if remaining as i16 > 0 {
        return;
    }
    let query = Query {
        field: field.into(),
        value: signed(r, a + VALUE) as u32,
        mode: 1,
        range: range(r, a) as u32,
        cutoff: 0xffff0000,
        prefer_priority: 0,
    };
    let target = host.find(r, body, query);
    r.set_u32(a + SCAN_TARGET, target.map_or(0, Actor::key));
    r.set_u16(a + COUNTDOWN, 1500);
    if let Some(target) = target {
        r.set_u32(a + SCAN_ID, target.id(r));
    }
}

fn target(
    r: Records<'_>,
    body: Actor,
    elapsed: u32,
    independent: bool,
    host: &impl aiming::Events,
) -> (i32, i32) {
    let a = body.key();
    if independent {
        let field = r.u8(a + FIELD);
        if field == 0 {
            return ((signed(r, a + YAW) + 2048) & 4095, 0);
        }
        scan(r, body, elapsed, field, host);
    }
    let home = (signed(r, a + HOME), 0);
    let target = if independent {
        Actor::at(r.u32(a + SCAN_TARGET)).filter(|other| other.id(r) == r.u32(a + SCAN_ID))
    } else {
        cadence::current_target(r, a + aiming::WEAPON)
    };
    let Some(other) = target else { return home };
    let offset = aiming::offset(r, body, other);
    if independent {
        let gap = folded_length(offset)
            .wrapping_sub(body.shape().volume_radius(r))
            .wrapping_sub(other.shape().volume_radius(r));
        if gap >= range(r, a) {
            return home;
        }
    }
    aiming::angles(r, offset, r.u8(a + FLAGS) & AIM_PITCH != 0)
}

fn rotate(r: Records<'_>, body: Actor, changes: &Tick, yaw: i32, pitch: i32, roll: i32) {
    body.shape().set_basis(r, world_axes(r, yaw, pitch, roll));
    changes.rotation(
        body.key() + fields::BASIS,
        yaw as u32,
        pitch as u32,
        roll as u32,
    );
    body.shape().refresh_center(r);
}

fn movement(r: Records<'_>, a: u32, elapsed: u32) -> i32 {
    signed(r, a + RATE).wrapping_mul(elapsed as i32)
}

fn spin(r: Records<'_>, body: Actor, elapsed: u32, changes: &Tick) {
    let a = body.key();
    let yaw = signed(r, a + YAW).wrapping_add(movement(r, a, elapsed)) & 4095;
    r.set_u16(a + YAW, yaw as u16);
    rotate(r, body, changes, signed(r, a + SPIN_AXIS), 0, yaw);
}

fn track(r: Records<'_>, body: Actor, elapsed: u32, (mut yaw, pitch): (i32, i32), changes: &Tick) {
    let a = body.key();
    let current = signed(r, a + YAW);
    let incline = signed(r, a + PITCH);
    if current != yaw && r.u8(a + FLAGS) & LIMIT_YAW != 0 {
        yaw = aiming::limit(yaw, signed(r, a + HOME));
    }
    if (current, incline) == (yaw, pitch) {
        return;
    }
    let step = movement(r, a, elapsed);
    let turn = |axis, from, to| {
        if from == to {
            return from;
        }
        let next = aiming::advance(from, to, step);
        r.set_u16(a + axis, next as u16);
        next
    };
    let yaw = turn(YAW, current, yaw);
    let pitch = turn(PITCH, incline, pitch);
    rotate(r, body, changes, yaw, pitch, 0);
    crate::contacts::store_vector(r, a + 120, vector(r, a + 68));
}

pub fn update(
    r: Records<'_>,
    body: Actor,
    elapsed: u32,
    host: &impl aiming::Events,
    changes: &Tick,
) {
    commands(r, body, host);
    if r.u32(body.shape().key()) == 0 {
        return;
    }
    let a = body.key();
    let weapon = a + aiming::WEAPON;
    if r.u32(weapon) != 0 {
        cadence::update(r, host, weapon, elapsed as u16, body, 0, 1);
    }
    let flags = r.u8(a + FLAGS);
    if flags & INHIBITED == 0 {
        if flags & SPINNING != 0 {
            spin(r, body, elapsed, changes);
        } else if flags & TRACKING != 0 {
            let request = target(r, body, elapsed, flags & USE_CADENCE == 0, host);
            track(r, body, elapsed, request, changes);
        }
    }
    let model = r.u32(body.shape().key());
    if model != 0 && r.u32(model + 16) != 0 {
        host.step(r, body, elapsed);
        host.bounds(r, body, r.u16(a + aiming::FRAME) as i16);
    }
}
