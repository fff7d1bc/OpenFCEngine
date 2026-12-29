//! Mission records are read field by field because a descriptor can
//! overlap the destination. Runtime children instead inherit a snapshot,
//! taken at a specific point in their parent's update.
use super::{Actor, Records, class, handler, messages};
use crate::actors::fields::{
    BANDS, CENTER, CHANNEL, CLASS, CONTACT_DAMAGE as DAMAGE, DAMAGE_KIND as LEVEL, DIRECTION,
    EVENT_SCRIPT, GROUP, HEALTH, HIT_SCRIPT, KILLER, MARKER, MAX_HEALTH as LIMIT, NUMBER, POSITION,
    REMAINS, RETIRE_SCRIPT, TEAM, U_SHIFT, V_SHIFT, VOICE,
};
use crate::contacts::{Shape, store_vector, vector};
use crate::geometry::Vec3;
mod children;
mod link;
pub use children::{attach, create_part, create_remains, part, proxy, remains};
pub use link::linked;

const ANIMATIONS: u32 = 16;

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Seed {
    pub position: Vec3,
    pub flags: u32,
    pub number: u16,
    pub health: u16,
    pub damage: u16,
    pub kind: u8,
    pub team: u8,
    pub group: u8,
    pub marker: u8,
    pub damage_kind: u8,
    pub bands: u8,
    pub channel: u8,
    pub u_shift: u8,
    pub v_shift: u8,
}

#[derive(Clone, Copy)]
#[repr(C)]
pub struct Part {
    pub parent: u32,
    pub model_slot: u32,
    pub speed: i32,
    pub heading: i16,
    pub socket: u8,
    pub flags: u8,
}

#[derive(Clone, Copy)]
#[repr(C)]
pub struct Wreck {
    pub model: u32,
    pub pose: u32,
}

/// A child model shares the owner's definition but can have separate
/// resource slots, without the owner's event scripts.
#[derive(Clone, Copy)]
#[repr(C)]
pub struct Link {
    pub definition: u32,
    pub model_slot: u32,
    pub remains_slot: u32,
}

#[derive(Clone, Copy)]
#[repr(C)]
pub struct Setup {
    pub handler: u32,
    pub references: u32,
    pub definition: u32,
    pub hooks: u32,
}

#[derive(Clone, Copy)]
pub enum Source {
    Order(u32),
    Loaded(Setup),
    Linked(Link),
    Local(Seed),
}

#[derive(Clone, Copy)]
pub enum Child {
    Linked(Link),
    Proxy(Actor),
    Part(Part),
    Remains(Wreck),
}

pub trait Services {
    fn effect(&self, r: Records<'_>, actor: Actor);
    fn clip(&self, r: Records<'_>, header: u32, track: u32);
    fn socket(&self, r: Records<'_>, instance: Shape, slot: u32) -> Vec3;
    fn spawn(&self, r: Records<'_>, seed: Seed, child: Child) -> u32;
    fn prop(&self, r: Records<'_>, id: u32, model: u32, duration: u32, pose: u32) -> bool;
    fn tag(&self, handler: u32, impact: u8, part: u32, view: u32) -> u8;
    fn ranked(&self, r: Records<'_>, position: Vec3, rank: i32) -> i32;
    fn ground(&self, r: Records<'_>, position: Vec3) -> (i32, Vec3);
}

fn resource(r: Records<'_>, slot: u32) -> u32 {
    if slot == 0 { 0 } else { r.u32(slot) }
}

impl Source {
    pub fn definition(self, r: Records<'_>) -> u32 {
        match self {
            Self::Order(key) => r.u32(key + 8),
            Self::Loaded(setup) => setup.definition,
            Self::Linked(link) => link.definition,
            Self::Local(_) => 0,
        }
    }
    pub fn references(self, r: Records<'_>) -> u32 {
        match self {
            Self::Order(key) => r.u32(key + 4),
            Self::Loaded(setup) => setup.references,
            _ => 0,
        }
    }
    fn hooks(self, r: Records<'_>) -> u32 {
        match self {
            Self::Order(key) => r.u32(key + 12),
            Self::Loaded(setup) => setup.hooks,
            _ => 0,
        }
    }
}

/// A script may reuse the model after creation. Read the contact center
/// from the frame selected by the last clip call.
fn center(r: Records<'_>, body: Actor) {
    if r.u32(body.shape().key()) != 0 {
        body.shape().refresh_center(r);
    }
}

fn model(r: Records<'_>, body: Actor, source: Source) {
    let actor = body.key();
    let shape = body.shape();
    let table = source.references(r);
    let linked = if let Source::Linked(link) = source {
        Some(link)
    } else {
        None
    };
    if table != 0 || linked.is_some() {
        let slot = linked.map_or_else(|| r.u32(table + 8), |link| link.model_slot);
        shape.initialize(r, resource(r, slot), body.flags(r));
        // Binding the model can overwrite the remains slot itself.
        let slot = linked.map_or_else(|| r.u32(table + 16), |link| link.remains_slot);
        r.set_u32(actor + REMAINS, resource(r, slot));
    } else {
        shape.reset_basis(r);
        r.set_u32(actor + REMAINS, 0);
        // A seed without a resource bundle leaves the frame intact.
        shape.clear_model(r);
    }
}

fn bind(r: Records<'_>, body: Actor, definition: u32, seed: Option<Seed>) {
    use crate::actors::storage::CHANNEL_ACTIVE;
    const END_GUARD: u32 = 0x0100_0000;
    let actor = body.key();
    let byte =
        |offset, field: fn(Seed) -> u8| seed.map_or_else(|| r.u8(definition + offset), field);
    let half =
        |offset, field: fn(Seed) -> u16| seed.map_or_else(|| r.u16(definition + offset), field);
    r.set_u8(actor + U_SHIFT, byte(34, |s| s.u_shift));
    r.set_u8(actor + V_SHIFT, byte(35, |s| s.v_shift));
    r.set_u8(actor + TEAM, byte(28, |s| s.team));
    r.set_u16(actor + NUMBER, half(0, |s| s.number));
    r.set_u8(actor + GROUP, byte(29, |s| s.group));
    r.set_u8(actor + CLASS, byte(4, |s| s.kind));
    r.set_u8(actor + LEVEL, byte(31, |s| s.damage_kind).min(15));
    r.set_u8(actor + BANDS, byte(32, |s| s.bands));
    r.set_u8(actor + CHANNEL, byte(33, |s| s.channel));
    r.set_u8(actor + VOICE, 255);
    r.set_u16(actor + HEALTH, half(24, |s| s.health));
    r.set_u16(actor + DAMAGE, half(26, |s| s.damage));
    r.set_u8(actor + MARKER, byte(30, |s| s.marker));
    let mut flags = seed.map_or_else(|| r.u32(definition + 20), |s| s.flags) & !CHANNEL_ACTIVE;
    r.set_u16(actor + LIMIT, r.u16(actor + HEALTH));
    if flags & crate::damage::REJECT != 0 {
        flags |= END_GUARD;
    }
    body.set_flags(r, flags);
}

pub fn initialize(r: Records<'_>, host: &impl Services, body: Actor, source: Source) {
    for slot in 0..messages::INBOX {
        r.set_u8(messages::slot(body, slot), 0);
    }
    let actor = body.key();
    let hooks = source.hooks(r);
    let definition = source.definition(r);
    let seed = if let Source::Local(seed) = source {
        Some(seed)
    } else {
        None
    };
    if hooks == 0 {
        for offset in [RETIRE_SCRIPT, HIT_SCRIPT, EVENT_SCRIPT] {
            r.set_u32(actor + offset, 0);
        }
    } else {
        for i in 0..3 {
            r.set_u32(actor + HIT_SCRIPT + 4 * i, r.u32(hooks + 36 + 4 * i));
        }
    }
    bind(r, body, definition, seed);
    model(r, body, source);
    // Read coordinates again for the bounds, even if the first write
    // overlapped the descriptor from which they came.
    let coordinate = |i: u32| {
        seed.map_or_else(
            || r.u32(definition + 8 + 4 * i),
            |s| s.position[i as usize] as u32,
        )
    };
    for i in 0..3 {
        r.set_u32(actor + POSITION + 4 * i, coordinate(i));
    }
    for i in 0..3 {
        r.set_u32(actor + CENTER + 4 * i, coordinate(i));
    }
    for i in 0..5 {
        r.set_u32(actor + DIRECTION + 4 * i, 0);
    }
    r.set_u16(actor + 144, 0x7f00);
    r.set_u32(actor + KILLER, u32::MAX);
    host.effect(r, body);
}

fn clip_if_present(r: Records<'_>, host: &impl Services, body: Actor, track: u32) {
    let model = r.u32(body.shape().key());
    if model != 0 {
        let header = r.u32(model + ANIMATIONS);
        if header != 0 {
            host.clip(r, header, track);
        }
    }
}

#[cfg(test)]
mod tests;
