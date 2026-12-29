//! Runtime children share only selected fields. A proxy can be recolored
//! during socket selection, while a weapon mount keeps the earlier colors.
use super::*;
use crate::actors::fields::{BASIS as POSE, FORWARD};
use crate::actors::pilots::OWNER;
use crate::actors::wreckage;

const TRACK: u32 = 160;

fn inherit(r: Records<'_>, owner: Actor, kind: u8) -> Seed {
    let actor = owner.key();
    Seed {
        kind,
        number: owner.number(r),
        group: r.u8(actor + GROUP),
        team: r.u8(actor + TEAM),
        flags: owner.flags(r),
        health: r.u16(actor + HEALTH),
        damage: r.u16(actor + DAMAGE),
        ..Seed::default()
    }
}

pub fn attach(r: Records<'_>, host: &impl Services, owner: Actor) -> u32 {
    let mut seed = inherit(r, owner, class::PLAYER_PROXY);
    seed.position = host.socket(r, owner.shape(), 0);
    seed.u_shift = r.u8(owner.key() + U_SHIFT);
    seed.v_shift = r.u8(owner.key() + V_SHIFT);
    host.spawn(r, seed, Child::Proxy(owner))
}

pub fn proxy(r: Records<'_>, host: &impl Services, body: Actor, seed: Seed, owner: u32) {
    const PROXY_MODEL: u32 = 224;
    let actor = body.key();
    initialize(r, host, body, Source::Local(seed));
    r.set_u32(actor + OWNER, owner);
    let shape = body.shape();
    shape.initialize(r, r.u32(owner + PROXY_MODEL), 0);
    let draw = shape.key() + crate::contacts::DRAW_FLAGS;
    r.set_u8(draw, r.u8(draw) | 0x30);
    let model = r.u32(shape.key());
    if model != 0 {
        host.clip(r, r.u32(model + ANIMATIONS), actor + TRACK);
    }
    r.set_u32(actor + REMAINS, 0);
    shape.set_origin(r, seed.position);
    body.set_flags(r, (body.flags(r) & !0x4000_0000) | 0x00a2_0210);
    center(r, body);
}

pub fn create_remains(r: Records<'_>, host: &impl Services, owner: Actor) -> u32 {
    const FIRST_PART: u32 = 344;
    const PATROL_MODE: u32 = 351;
    const DYING: u8 = 7;
    const VIEW_X: u32 = 0x4a39b8 + 4;
    let actor = owner.key();
    if let Some(duration) = wreckage::duration(owner.flags(r))
        && host.prop(
            r,
            owner.id(r).wrapping_add(0x10000),
            r.u32(actor + REMAINS),
            duration,
            actor + POSE,
        )
    {
        return u32::MAX;
    }
    // A failed prop can change the remains, owner and live flags.
    let kind = owner.handler(r);
    let part = if kind == handler::CARRIER {
        r.u32(actor + FIRST_PART)
    } else {
        0
    };
    let view = if kind == handler::RIG && r.u8(actor + PATROL_MODE) != DYING {
        r.u32(VIEW_X)
    } else {
        0
    };
    let wreck = Wreck {
        model: r.u32(actor + REMAINS),
        pose: actor + POSE,
    };
    let seed = Seed {
        kind: class::REMAINS,
        flags: wreckage::descriptor(owner.flags(r)),
        team: host.tag(kind, r.u8(actor + BANDS), part, view),
        position: vector(r, actor + POSITION),
        ..Seed::default()
    };
    let key = host.spawn(r, seed, Child::Remains(wreck));
    r.u32(key + 8)
}

pub fn remains(r: Records<'_>, host: &impl Services, body: Actor, seed: Seed, wreck: Wreck) {
    initialize(r, host, body, Source::Local(seed));
    body.shape().initialize(r, wreck.model, 0);
    let actor = body.key();
    for i in 0..9 {
        r.set_u32(actor + POSE + 4 * i, r.u32(wreck.pose + 4 * i));
    }
    store_vector(r, actor + DIRECTION, vector(r, actor + FORWARD));
    center(r, body);
}

const BY_SPEED: u8 = 2;
const NO_WEAPON: u8 = 4;

pub fn create_part(
    r: Records<'_>,
    host: &impl Services,
    owner: Actor,
    definition: u32,
    index: u32,
    model_slot: u32,
    squad: bool,
) -> u32 {
    let flags = r.u8(definition + 76 + index);
    let socket = if squad {
        index
    } else if flags & (BY_SPEED | NO_WEAPON) == BY_SPEED {
        2
    } else {
        0
    };
    let part = Part {
        parent: owner.key(),
        model_slot,
        socket: socket as u8,
        flags,
        speed: i32::from(r.u16(definition + 72) as i16) << 8,
        heading: r.u16(definition + 74) as i16,
    };
    let mut seed = inherit(r, owner, class::COMPOUND_PART);
    seed.flags &= !0x8000_2000;
    seed.damage_kind = r.u8(owner.key() + LEVEL) & 15;
    seed.u_shift = r.u8(owner.key() + U_SHIFT);
    seed.v_shift = r.u8(owner.key() + V_SHIFT);
    seed.bands = r.u8(definition + if squad { 80 } else { 77 } + index);
    seed.position = host.socket(r, owner.shape(), socket);
    host.spawn(r, seed, Child::Part(part))
}

const HINGE_PARENT: u32 = 236;
const HINGE_FLAGS: u32 = 232;
const PART_TRACK: u32 = 200;

/// Speed uses signed truncation first and an arithmetic shift second.
pub(super) fn socket_rate(speed: i32) -> i32 {
    (speed / 218) >> 4
}

pub(super) fn part_flags(current: u32, control: u8) -> u32 {
    const DETACHED: u8 = 1;
    const LOST_LOCK: u32 = 0x20001;
    let mut flags = current | 0x800000;
    // Detached parts keep any inherited attachment bit.
    if control & DETACHED == 0 {
        flags |= 0x200000;
    }
    if control & (DETACHED | 0x40) != 0 {
        flags & !LOST_LOCK
    } else {
        flags | 1
    }
}

fn hinge(r: Records<'_>, actor: u32, part: Part) -> u8 {
    const LIMIT_YAW: u16 = 0x4000;
    const FIXED_YAW: u16 = 0x20;
    const PARENT_WORLD: u16 = 0x1000;
    const HOME: u32 = 228;
    const SOCKET: u32 = 230;
    const YAW: u32 = 220;
    const PITCH: u32 = 222;
    const RATE: u32 = 224;
    // -1 and -2 are authored sentinels. More negative values store
    // the magnitude as a yaw limit, including the 0x8000 bit pattern.
    let mut control = r.u16(actor + HINGE_FLAGS);
    let home = if part.heading < -2 {
        control |= LIMIT_YAW;
        r.set_u16(actor + HINGE_FLAGS, control);
        part.heading.unsigned_abs()
    } else {
        part.heading as u16
    };
    r.set_u16(actor + HOME, home);
    r.set_u8(actor + SOCKET, part.socket);
    let mut yaw = 0;
    if control & FIXED_YAW != 0 {
        yaw = home;
        // A clip can replace the parent. The replacement selects world
        // space, but the original still supplies the angle.
        let parent = r.u32(actor + HINGE_PARENT);
        if r.u16(parent + 280) & PARENT_WORLD != 0 {
            yaw = home.wrapping_add(r.u16(part.parent + 298)) & 4095;
            r.set_u16(actor + HOME, yaw);
        }
    }
    r.set_u16(actor + YAW, yaw);
    r.set_u16(actor + PITCH, 0);
    r.set_u32(actor + RATE, socket_rate(part.speed) as u32);
    control as u8
}

pub fn part(r: Records<'_>, host: &impl Services, body: Actor, seed: Seed, part: Part) {
    const LATCH: u32 = 231;
    const SELECTOR: u32 = 166;
    const WEAPON: u32 = 160;
    initialize(r, host, body, Source::Local(seed));
    let actor = body.key();
    r.set_u16(actor + HINGE_FLAGS, part.flags.into());
    r.set_u32(actor + HINGE_PARENT, part.parent);
    if part.model_slot != 0 {
        body.shape().initialize(r, r.u32(part.model_slot), 0);
        clip_if_present(r, host, body, actor + PART_TRACK);
    } else {
        r.set_u32(body.shape().key(), 0);
        r.set_u32(body.shape().key() + crate::contacts::VOLUME_RADIUS, 0);
        store_vector(r, actor + CENTER, seed.position);
    }
    r.set_u8(actor + LATCH, 0);
    r.set_u32(actor + REMAINS, 0);
    let control = hinge(r, actor, part);
    body.shape().set_origin(r, seed.position);
    if control & NO_WEAPON != 0 {
        r.set_u8(actor + SELECTOR, 0);
    } else {
        for offset in (WEAPON..PART_TRACK).step_by(4) {
            r.set_u32(actor + offset, r.u32(part.parent + offset));
        }
        r.set_u32(actor + EVENT_SCRIPT, r.u32(part.parent + EVENT_SCRIPT));
    }
    body.set_flags(r, part_flags(body.flags(r), control));
    center(r, body);
}
