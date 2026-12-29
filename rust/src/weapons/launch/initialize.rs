//! Runtime initialization continues with the actor's model after shared
//! setup. Animation callbacks can still change tagged identities.
use super::{
    Actor, Events, Flight, Guided, MOTION, Projectile, Records, SPEED, Vec3, vector, world,
};
use crate::actors::fields::{
    BANDS, CENTER, CHANNEL, CONTACT_DAMAGE as DAMAGE, HEALTH, MODEL, POSITION,
};
use crate::contacts::store_vector;
use crate::geometry::normalize;

const ANIMATION: u32 = 232;
const VELOCITY: u32 = 160;
const SOURCE: u32 = 200;
const SOURCE_ID: u32 = 204;
const TARGET_ID: u32 = 192;
const TARGET: u32 = 196;
const MODE: u32 = 224;
const SUBTYPE: u32 = 220;
const FIELD_SHOT: u8 = 21;
const RISING_SHOT: u8 = 19;
const PARENT_SHELL: u8 = 20;
const GUIDANCE_TICKS: u16 = 1500;

pub trait Setup: Events {
    fn model(&self, r: Records<'_>, actor: Actor, model: u32) {
        actor.shape().initialize(r, model, 0)
    }
    fn clip(&self, r: Records<'_>, clips: u32, state: u32);
    fn direction(&self, provided: Vec3) -> Vec3 {
        provided
    }
}

fn facing(r: Records<'_>, actor: Actor, forward: Vec3) {
    let lateral = [forward[2], 0, forward[0].wrapping_neg()];
    crate::weapons::projectile::facing(r, actor, forward, lateral);
}

fn bind_source(r: Records<'_>, key: u32, source: u32) {
    r.set_u32(key + SOURCE, source);
    if let Some(owner) = Actor::at(source) {
        let id = owner.id(r);
        r.set_u32(key + SOURCE_ID, id);
        if id as i32 <= 0 {
            r.set_u32(key + SOURCE, 0);
        }
    }
}

fn guided(r: Records<'_>, host: &impl Setup, actor: Actor, p: Projectile, shot: Guided) {
    let a = actor.key();
    host.model(r, actor, p.model);
    r.set_u8(a + SUBTYPE, shot.subtype);
    r.set_u8(a + 221, shot.selector);
    r.set_u16(a + 216, shot.operand);
    r.set_u8(a + BANDS, p.spec.bands);
    actor.set_flags(r, actor.flags(r) | 0x40000);
    let model = r.u32(a + MODEL);
    if model != 0 {
        let clips = r.u32(model + 16);
        if clips != 0 {
            host.clip(r, clips, a + ANIMATION);
        }
    }
    r.set_u32(a + MODE, u32::from(shot.target != 0));
    r.set_u8(a + 115, shot.effect);
    r.set_u16(a + 214, (host.draw() & 4095) as u16);

    // Range uses a coarse origin. Motion and collision keep full copies.
    let position = vector(r, a + POSITION);
    for (i, value) in position.into_iter().enumerate() {
        r.set_u16(a + 160 + 2 * i as u32, (value >> 8) as u16);
    }
    store_vector(r, a + 168, position);
    store_vector(r, a + CENTER, position);
    let spec = p.spec;
    let rate = i32::from(spec.rate as i16);
    let speed = if spec.acceleration != 0 {
        rate << 1
    } else {
        rate << 4
    };
    r.set_u32(a + SPEED, speed as u32);
    let subtype = r.u8(a + SUBTYPE);
    r.set_u16(a + 212, spec.rate);
    r.set_u16(a + 210, spec.acceleration);
    store_vector(r, a + 180, [0, 65536, 0]);
    if subtype == FIELD_SHOT {
        r.set_u16(a + HEALTH, spec.amount.wrapping_mul(2));
    }
    r.set_u16(a + DAMAGE, spec.amount);
    r.set_u8(a + CHANNEL, spec.channel);
    r.set_u32(a + TARGET, shot.target);
    r.set_u32(a + 228, shot.options);
    if let Some(target) = Actor::at(shot.target) {
        let id = target.id(r);
        r.set_u32(a + TARGET_ID, id);
        if id as i32 <= 0 {
            r.set_u32(a + TARGET, 0);
        }
    }
    if r.u32(a + TARGET) != 0 && subtype == RISING_SHOT && r.u32(a + MODE) == 1 {
        r.set_u32(a + MODE, 2);
    }
    bind_source(r, a, p.source.key);
    r.set_u16(a + 166, (world(spec.reach) >> 8) as u16);
    // A companion's producer lends its direction through the first draw.
    let direction = host.direction(shot.direction);
    store_vector(r, a + MOTION, direction);
    r.set_u16(a + 208, (world(spec.spread) >> 8) as u16);
    r.set_u16(a + 218, GUIDANCE_TICKS);
    actor.set_flags(r, (actor.flags(r) & !8192) | 0x800002);
    facing(r, actor, direction);
}

pub fn initialize(r: Records<'_>, host: &impl Setup, actor: Actor, p: Projectile) {
    let a = actor.key();
    if !matches!(p.flight, Flight::Guided(_)) {
        r.set_u8(a + BANDS, p.spec.bands);
        actor.shape().set_origin(r, p.origin);
        host.model(r, actor, p.model);
    }
    match p.flight {
        Flight::Guided(shot) => guided(r, host, actor, p, shot),
        Flight::Shell {
            target,
            subtype,
            effect,
            velocity,
        } => {
            r.set_u8(a + 181, effect);
            r.set_u8(a + 180, subtype);
            if subtype == PARENT_SHELL {
                actor.set_flags(r, actor.flags(r) | 0x200000);
            }
            r.set_u16(a + HEALTH, p.health);
            r.set_u16(a + DAMAGE, p.spec.amount);
            r.set_u32(a + 172, p.gravity as u32);
            r.set_u32(a + 176, world(p.spec.spread) as u32);
            r.set_u8(a + CHANNEL, p.spec.channel);
            r.set_u32(a + 188, target);
            // Shells retain the full source ID, including nonpositive IDs.
            r.set_u32(a + 192, p.source.key);
            r.set_u32(a + 196, r.u32(p.source.key + 8));
            store_vector(r, a + 200, vector(r, p.source.key + CENTER));
            store_vector(r, a + VELOCITY, velocity);
            let id = Actor::at(r.u32(a + 188)).map_or(0, |t| t.id(r));
            r.set_u32(a + 184, id);
            actor.set_flags(r, (actor.flags(r) & !8192) | 0x840002);
        }
        Flight::Mine {
            mode,
            timer,
            radius,
            velocity,
        } => {
            r.set_u16(a + HEALTH, p.health);
            r.set_u16(a + DAMAGE, p.spec.amount);
            r.set_u32(a + 184, p.gravity as u32);
            r.set_u32(a + 188, world(p.spec.spread) as u32);
            r.set_u32(a + 192, mode);
            r.set_u32(a + 196, timer as u32);
            r.set_u8(a + CHANNEL, p.spec.channel);
            r.set_u16(a + 210, radius);
            bind_source(r, a, p.source.key);
            r.set_u8(a + 208, 0);
            actor.set_flags(r, (actor.flags(r) & !8192) | 0x840002);
            store_vector(r, a + VELOCITY, velocity);
            let direction = if velocity == [0; 3] {
                [0, 0, 65536]
            } else {
                normalize(r, velocity)
            };
            store_vector(r, a + MOTION, direction);
            facing(r, actor, direction);
        }
    }
    if r.u32(a + MODEL) != 0 {
        actor.shape().refresh_center(r);
    }
}
