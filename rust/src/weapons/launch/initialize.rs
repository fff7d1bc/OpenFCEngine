//! Runtime initialization continues with the actor's model after shared
//! setup. Animation callbacks can still change tagged identities.
use super::{
    Actor, Events, Flight, Guided, MOTION, Projectile, Records, SPEED, Vec3, vector, world,
};
use crate::actors::fields::{
    BANDS, CENTER, CHANNEL, CONTACT_DAMAGE as DAMAGE, HEALTH, ID, MODEL, POSITION,
};
use crate::contacts::store_vector;
use crate::geometry::normalize;

use crate::weapons::projectile::layout::{SOURCE, VELOCITY, mine, shell, shot};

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
    r.set_u32(key + SOURCE.key, source);
    if let Some(owner) = Actor::at(source) {
        let id = owner.id(r);
        r.set_u32(key + SOURCE.id, id);
        if id as i32 <= 0 {
            r.set_u32(key + SOURCE.key, 0);
        }
    }
}

fn guided(r: Records<'_>, host: &impl Setup, actor: Actor, p: Projectile, guide: Guided) {
    let a = actor.key();
    host.model(r, actor, p.model);
    r.set_u8(a + shot::SUBTYPE, guide.subtype);
    r.set_u8(a + shot::SELECTOR, guide.selector);
    r.set_u16(a + shot::OPERAND, guide.operand);
    r.set_u8(a + BANDS, p.spec.bands);
    actor.set_flags(r, actor.flags(r) | crate::effects::groups::EXPLICIT_ID);
    let model = r.u32(a + MODEL);
    if model != 0 {
        let clips = r.u32(model + 16);
        if clips != 0 {
            host.clip(r, clips, a + shot::ANIMATION);
        }
    }
    r.set_u32(a + shot::MODE, u32::from(guide.target != 0));
    r.set_u8(a + shot::CHILD_EFFECT, guide.effect);
    r.set_u16(a + shot::SPIN, (host.draw() & 4095) as u16);

    // Range uses a coarse origin. Motion and collision keep full copies.
    let position = vector(r, a + POSITION);
    for (i, value) in position.into_iter().enumerate() {
        r.set_u16(a + shot::ORIGIN + 2 * i as u32, (value >> 8) as u16);
    }
    store_vector(r, a + shot::PREVIOUS, position);
    store_vector(r, a + CENTER, position);
    let spec = p.spec;
    let rate = i32::from(spec.rate as i16);
    let speed = if spec.acceleration != 0 {
        rate << 1
    } else {
        rate << 4
    };
    r.set_u32(a + SPEED, speed as u32);
    let subtype = r.u8(a + shot::SUBTYPE);
    r.set_u16(a + shot::NOMINAL, spec.rate);
    r.set_u16(a + shot::ACCELERATION, spec.acceleration);
    store_vector(r, a + shot::BANK, [0, 65536, 0]);
    if subtype == shot::FIELD_SHOT {
        r.set_u16(a + HEALTH, spec.amount.wrapping_mul(2));
    }
    r.set_u16(a + DAMAGE, spec.amount);
    r.set_u8(a + CHANNEL, spec.channel);
    r.set_u32(a + shot::TARGET.key, guide.target);
    r.set_u32(a + shot::OPTIONS, guide.options);
    if let Some(target) = Actor::at(guide.target) {
        let id = target.id(r);
        r.set_u32(a + shot::TARGET.id, id);
        if id as i32 <= 0 {
            r.set_u32(a + shot::TARGET.key, 0);
        }
    }
    if r.u32(a + shot::TARGET.key) != 0
        && subtype == shot::RISING_SHOT
        && r.u32(a + shot::MODE) == shot::TRACK
    {
        r.set_u32(a + shot::MODE, shot::RISE);
    }
    bind_source(r, a, p.source.key);
    r.set_u16(a + shot::RANGE, (world(spec.reach) >> 8) as u16);
    // A companion's producer lends its direction through the first draw.
    let direction = host.direction(guide.direction);
    store_vector(r, a + MOTION, direction);
    r.set_u16(a + shot::BLAST, (world(spec.spread) >> 8) as u16);
    r.set_u16(a + shot::TIMER, shot::GUIDANCE_TICKS);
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
            r.set_u8(a + shell::EFFECT, effect);
            r.set_u8(a + shell::SUBTYPE, subtype);
            if subtype == shell::PARENT {
                actor.set_flags(r, actor.flags(r) | 0x200000);
            }
            r.set_u16(a + HEALTH, p.health);
            r.set_u16(a + DAMAGE, p.spec.amount);
            r.set_u32(a + shell::GRAVITY, p.gravity as u32);
            r.set_u32(a + shell::BLAST, world(p.spec.spread) as u32);
            r.set_u8(a + CHANNEL, p.spec.channel);
            r.set_u32(a + shell::TARGET.key, target);
            // Shells retain the full source ID, including nonpositive IDs.
            r.set_u32(a + shell::SOURCE.key, p.source.key);
            r.set_u32(a + shell::SOURCE.id, r.u32(p.source.key + ID));
            store_vector(
                r,
                a + shell::SOURCE_CENTER,
                vector(r, p.source.key + CENTER),
            );
            store_vector(r, a + VELOCITY, velocity);
            let id = Actor::at(r.u32(a + shell::TARGET.key)).map_or(0, |t| t.id(r));
            r.set_u32(a + shell::TARGET.id, id);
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
            r.set_u32(a + mine::GRAVITY, p.gravity as u32);
            r.set_u32(a + mine::BLAST, world(p.spec.spread) as u32);
            r.set_u32(a + mine::MODE, mode);
            r.set_u32(a + mine::REMAINING, timer as u32);
            r.set_u8(a + CHANNEL, p.spec.channel);
            r.set_u16(a + mine::RADIUS, radius);
            bind_source(r, a, p.source.key);
            r.set_u8(a + mine::STATE, 0);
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
