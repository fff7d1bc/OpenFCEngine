//! A turret or capture point can share a definition with a base and
//! another gun. Each gun keeps an independent pose and firing clock.
use super::{
    Actor, Records,
    aiming::{self, signed},
    capture, class,
    factory::Link,
};
use crate::{
    contacts::vector,
    geometry::{Vec3, world_axes},
    terrain,
    weapons::cadence,
};

mod pose;
pub use pose::update;
#[cfg(test)]
mod tests;

pub const BYTES: u32 = 280;
const VALUE: u32 = 220;
const FIELD: u32 = 222;
const FLAGS: u32 = 223;
const SCAN_TARGET: u32 = 224;
const SCAN_ID: u32 = 228;
const RATE: u32 = 232;
const RANGE: u32 = 234;
const HOME: u32 = 236;
const COUNTDOWN: u32 = 240;
const SPIN_AXIS: u32 = 240;
const YAW: u32 = 242;
const PITCH: u32 = 244;
const EXTRA: u32 = 256;
const LINK: u32 = 260;
const MODELS: u32 = 264;
const MODEL_COUNT: u32 = 4;
const MULTI_MODEL: u8 = 30;
const TWO_GUNS: u8 = 33;
const SINGLE_GUN: u8 = 6;

const TRACKING: u8 = 1;
const SPINNING: u8 = 2;
const INHIBITED: u8 = 4;
const AIM_PITCH: u8 = 8;
const USE_CADENCE: u8 = 16;
const SUPPORT: u8 = 32;
const LIMIT_YAW: u8 = 64;

const KIND: u32 = 4;
const FIRST: u32 = 32;
const SECOND: u32 = 33;
const DEF_YAW: u32 = 56;
const OPTIONS: u32 = 64;
const SCAN: u8 = 4;
const CADENCE: u8 = 1;
const VERTICAL: u8 = 2;
const SPIN: u8 = 8;
const FLOOR: u8 = 16;
const LIMITED: u8 = 32;
const HIDE_BASE: u8 = 64;
const HIDE_GUN: u8 = 128;

pub trait Assembly {
    fn common(&self);
    fn references(&self) -> u32;
    fn base(&self, link: Link) -> u32;
    fn second(&self) -> u32;
    fn ranked(&self, point: Vec3, rank: i32) -> i32;
    fn clip(&self, header: u32, track: u32);
}

pub(super) fn linked(kind: u8) -> bool {
    matches!(kind, class::TURRET | TWO_GUNS | class::CAPTURE)
}

/// Use a single-gun class for nested creation. Restore the definition
/// but retain the four retargeted resource slots for the caller.
fn second_gun(r: Records<'_>, body: Actor, definition: u32, host: &impl Assembly) {
    let a = body.key();
    let yaw = r.u16(definition + DEF_YAW);
    r.set_u16(definition + DEF_YAW, r.u16(definition + 66));
    let refs = host.references();
    for i in [0, 4, 8, 12] {
        r.set_u32(refs + 4 + i, r.u32(refs + 36 + i));
    }
    r.set_u8(definition + KIND, SINGLE_GUN);
    let extra = host.second();
    r.set_u32(a + EXTRA, extra);
    r.set_u16(definition + DEF_YAW, yaw);
    r.set_u8(definition + KIND, TWO_GUNS);
    if let Some(gun) = Actor::at(extra) {
        let base = r.u32(a + LINK);
        r.set_u32(extra + EXTRA, a);
        r.set_u32(extra + LINK, base);
        gun.set_flags(r, gun.flags(r) | 0x0080_0000);
        let socket = crate::contacts::Shape::at(base + 40).socket(r, 1);
        gun.shape().set_origin(r, socket);
        gun.shape().refresh_center(r);
    }
}

fn build_base(r: Records<'_>, body: Actor, definition: u32, first: u8, host: &impl Assembly) {
    let a = body.key();
    let refs = host.references();
    let second = r.u8(definition + SECOND);
    let visible = r.u8(definition + OPTIONS) & HIDE_BASE == 0;
    r.set_u8(definition + FIRST, if visible { first } else { 0 });
    r.set_u8(definition + SECOND, 0);
    let base = host.base(Link {
        definition,
        model_slot: r.u32(refs + 24),
        remains_slot: r.u32(refs + 32),
    });
    r.set_u32(a + LINK, base);
    if let Some(child) = Actor::at(base) {
        r.set_u32(base + 180, a);
        child.set_flags(r, child.flags(r) | 0x00a0_0000);
        body.set_flags(r, body.flags(r) | 0x0080_0000);
    }
    if base != 0 && r.u8(definition + KIND) == TWO_GUNS {
        second_gun(r, body, definition, host);
    } else {
        r.set_u32(a + EXTRA, 0);
    }
    r.set_u8(definition + SECOND, second);
    if r.u8(definition + KIND) == class::CAPTURE {
        for i in 0..6 {
            r.set_u8(a + capture::TEAMS + i, r.u8(definition + 72 + i));
        }
        r.set_u16(a + capture::TRIGGER, r.u16(definition + 78));
        r.set_u8(a + capture::SIDE, 0);
        body.set_flags(r, body.flags(r) | 1);
    }
}

fn model_slots(r: Records<'_>, a: u32, definition: u32, host: &impl Assembly) {
    r.set_u32(a + LINK, 0);
    r.set_u32(a + EXTRA, 0);
    if r.u8(definition + KIND) == MULTI_MODEL {
        let refs = host.references();
        for i in 0..MODEL_COUNT {
            let resource = r.u32(refs + if i == 0 { 8 } else { 16 + 8 * i });
            let model = if resource == 0 { 0 } else { r.u32(resource) };
            r.set_u32(a + MODELS + 4 * i, model);
        }
    }
}

fn rate(value: i32, divisor: i32) -> u16 {
    // The division truncates toward zero. The following shift rounds down.
    ((value * 16 / divisor) >> 4) as u16
}

fn configure(r: Records<'_>, body: Actor, definition: u32) {
    let a = body.key();
    let options = r.u8(definition + OPTIONS);
    let mut mode = 0;
    if options & CADENCE != 0 {
        mode |= USE_CADENCE;
    }
    if options & VERTICAL != 0 {
        mode |= AIM_PITCH;
    }
    r.set_u8(a + FLAGS, mode);
    let yaw = signed(r, definition + DEF_YAW);
    body.shape().set_basis(r, world_axes(r, yaw, 0, 0));
    r.set_u16(a + PITCH, 0);
    r.set_u16(a + HOME, yaw as u16);
    r.set_u16(a + YAW, yaw as u16);
    let speed = signed(r, definition + 60);
    if options & (CADENCE | SCAN) != 0 {
        r.set_u16(a + RATE, rate(speed, 218));
        r.set_u16(a + RANGE, r.u16(definition + 62));
        r.set_u8(a + FLAGS, mode | TRACKING);
        r.set_u16(a + COUNTDOWN, 0);
        r.set_u32(a + SCAN_TARGET, 0);
        r.set_u8(a + FIELD, r.u8(definition + 53));
        r.set_u16(a + VALUE, r.u16(definition + 54));
        // Tracking wins at setup and also changes the shared definition.
        if options & SPIN != 0 {
            r.set_u8(definition + OPTIONS, options & !SPIN);
        }
    } else if options & SPIN != 0 {
        r.set_u16(a + RATE, rate(speed, 300));
        r.set_u16(a + SPIN_AXIS, yaw as u16);
        r.set_u8(a + FLAGS, mode | SPINNING);
    }
}

fn anchor(r: Records<'_>, body: Actor, definition: u32, host: &impl Assembly) {
    let a = body.key();
    if let Some(base) = Actor::at(r.u32(a + LINK)) {
        body.shape().set_origin(r, base.shape().socket(r, 0));
    } else {
        let rank = terrain::layer_rank(r.u8(definition + 52) as i8);
        let floor = host.ranked(vector(r, a + 80), rank);
        let offset = signed(r, definition + 58) << 4;
        r.set_u32(a + 84, floor.wrapping_add(offset) as u32);
    }
    cadence::initialize(r, definition + 36, a + aiming::WEAPON);
    let model = r.u32(body.shape().key());
    if model != 0 {
        let header = r.u32(model + 16);
        if header != 0 {
            host.clip(header, a + aiming::CLOCK);
        }
        body.shape().refresh_center(r);
    }
    if r.u8(definition + OPTIONS) & FLOOR != 0 {
        terrain::register_support(r, body, 0);
        r.set_u8(a + FLAGS, r.u8(a + FLAGS) | SUPPORT);
    }
    if r.u8(definition + OPTIONS) & LIMITED != 0 {
        r.set_u8(a + FLAGS, r.u8(a + FLAGS) | LIMIT_YAW);
    }
}

pub fn assemble(r: Records<'_>, body: Actor, definition: u32, host: &impl Assembly) {
    let first = r.u8(definition + FIRST);
    if r.u8(definition + OPTIONS) & HIDE_GUN != 0 {
        r.set_u8(definition + FIRST, 0);
    }
    host.common();
    if linked(r.u8(definition + KIND)) {
        build_base(r, body, definition, first, host);
    } else {
        model_slots(r, body.key(), definition, host);
    }
    r.set_u8(definition + FIRST, first);
    configure(r, body, definition);
    anchor(r, body, definition, host);
}

pub fn release(r: Records<'_>, body: Actor) {
    if r.u8(body.key() + FLAGS) & SUPPORT != 0 {
        terrain::unregister_support(r, body);
    }
    capture::release(r, body);
}

pub fn mirror(r: Records<'_>, body: Actor) {
    const TINT: u32 = 0x0200_0000;
    for slot in [body.key() + LINK, body.key() + EXTRA] {
        if let Some(child) = Actor::at(r.u32(slot)) {
            child.set_flags(r, child.flags(r) & !TINT | body.flags(r) & TINT);
            r.set_u16(r.u32(slot) + 28, body.health(r) as u16);
        }
    }
}

pub fn mark(r: Records<'_>, body: Actor) {
    for slot in [LINK, EXTRA] {
        if let Some(child) = Actor::at(r.u32(body.key() + slot)) {
            child.set_flags(r, child.flags(r) | 8);
        }
    }
}

pub fn accepts(r: Records<'_>, body: Actor, other: u32) -> bool {
    r.u32(body.key() + LINK) != other && r.u32(body.key() + EXTRA) != other
}
