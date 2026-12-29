//! Construction captures the owner's team, number and flags. Initialization
//! samples the source and target identities again, after actor allocation.
use super::{Actor, Launch, MOTION, PLAYER_DATA, Payload, Records, SPEED, Vec3, vector, world};
use crate::actors::pilots::CAMERA_ID;
use crate::actors::{class, factory::Seed, handler};
use crate::geometry::product;

mod aim;
mod initialize;
pub use aim::{arc, lead};
pub use initialize::{Setup, initialize};

use crate::camera::VIEW;
const MODEL_BOXES: u32 = 52;
const FIRST_RADIUS: u32 = 20;
const MINE_LIFETIME: u32 = 12;
const MINE_RADIUS: u32 = 4;

/// A moving shot can supply this description directly from a parent
/// projectile instead of reading a weapon definition.
#[derive(Clone, Copy, Debug, Default)]
#[repr(C)]
pub struct Spec {
    pub amount: u16,
    pub spread: u16,
    pub rate: u16,
    pub acceleration: u16,
    pub reach: u16,
    pub bands: u8,
    pub channel: u8,
}

impl Spec {
    pub fn load(r: Records<'_>, amount: u32) -> Self {
        Self {
            amount: r.u16(amount),
            spread: r.u16(amount + 2),
            rate: r.u16(amount + 6),
            acceleration: r.u16(amount + 8),
            reach: r.u16(amount + 10),
            bands: r.u8(amount + 14),
            channel: r.u8(amount + 18),
        }
    }
}

#[derive(Clone, Copy)]
pub struct Guided {
    pub direction: Vec3,
    pub target: u32,
    pub options: u32,
    pub operand: u16,
    pub subtype: u8,
    pub selector: u8,
    pub effect: u8,
}

#[derive(Clone, Copy)]
pub enum Flight {
    Guided(Guided),
    Shell {
        target: u32,
        subtype: u8,
        effect: u8,
        velocity: Vec3,
    },
    Mine {
        mode: u32,
        timer: i32,
        radius: u16,
        velocity: Vec3,
    },
}

#[derive(Clone, Copy)]
pub struct Source {
    pub key: u32,
    pub number: u16,
    pub team: u8,
    pub group: u8,
    pub flags: u32,
}

impl Source {
    fn capture(r: Records<'_>, key: u32, flags: u32) -> Self {
        let marker = if r.u8(key + 22) == class::PLAYER_PROXY {
            0xc000
        } else {
            0x8000
        };
        Self {
            key,
            number: r.u16(key + 20) | marker,
            team: r.u8(key + 24),
            group: r.u8(key + 23),
            flags: ((flags | 8) & !256) | (r.u32(key + 36) & 256),
        }
    }
}

#[derive(Clone, Copy)]
pub struct Projectile {
    pub origin: Vec3,
    pub source: Source,
    pub model: u32,
    pub health: u16,
    pub spec: Spec,
    pub gravity: i32,
    pub flight: Flight,
}

impl Projectile {
    /// The handler selects a size and behavior. Its authored class is
    /// separate and is visible to the first effect before launch.
    pub fn actor_seed(self) -> (u32, Seed) {
        let (handler, kind) = match self.flight {
            Flight::Guided(_) => (handler::SHOT, class::SHOT),
            Flight::Shell { .. } => (handler::SPLIT, class::SPLIT),
            Flight::Mine { .. } => (handler::MINE, class::MINE),
        };
        let seed = Seed {
            position: self.origin,
            flags: self.source.flags,
            number: self.source.number,
            health: self.health,
            damage: self.spec.amount,
            kind,
            team: self.source.team,
            group: self.source.group,
            channel: self.seed_channel(),
            ..Seed::default()
        };
        (handler, seed)
    }

    /// A guided companion brings its own model and launch parameters.
    pub fn companion(
        r: Records<'_>,
        origin: Vec3,
        source: u32,
        flags: u32,
        model: u32,
        spec: Spec,
        shot: Guided,
    ) -> Self {
        Self {
            origin,
            source: Source::capture(r, source, flags),
            model,
            health: 40,
            gravity: 0,
            spec,
            flight: Flight::Guided(shot),
        }
    }
    /// Only a mine publishes its channel as part of the actor seed.
    pub fn seed_channel(self) -> u8 {
        if matches!(self.flight, Flight::Mine { .. }) {
            self.spec.channel
        } else {
            0
        }
    }
}

pub trait Events {
    fn draw(&self) -> u32;
    fn select_camera(&self, r: Records<'_>, slot: u32);
}

fn countdown(lifetime: i16, draw: u32) -> i32 {
    let life = i32::from(lifetime);
    life + ((draw & 31) as i32 * life) / 64
}

pub fn prepare(
    r: Records<'_>,
    events: &impl Events,
    launch: &mut Launch,
    payload: Payload,
) -> Projectile {
    let descriptor = r.u32(launch.descriptor);
    let amount = launch.amount;
    let spec = Spec::load(r, amount);
    let model = if descriptor == 0 && matches!(payload, Payload::Moving { .. }) {
        0
    } else {
        r.u32(descriptor)
    };
    let source = Source::capture(r, launch.source, launch.flags);
    let mut health = 40;
    let mut gravity = world(spec.reach);
    let flight = match payload {
        Payload::Moving {
            direction,
            target,
            kind,
            options,
            selector,
            operand,
            effect,
        } => Flight::Guided(Guided {
            direction,
            target,
            options,
            selector,
            operand,
            subtype: kind,
            effect,
        }),
        Payload::Split {
            target,
            point,
            kind,
            effect,
        } => {
            // A lobbed shell raises the live muzzle before solving its arc.
            // A timed charge stays exactly where it was placed.
            let velocity = if let Some(point) = point {
                let boxes = r.u32(model + MODEL_BOXES);
                let radius = world(r.u16(boxes + FIRST_RADIUS));
                launch.origin[1] = launch.origin[1].wrapping_add(radius);
                arc(r, world(spec.rate), launch.origin, point, gravity)
            } else {
                [0; 3]
            };
            Flight::Shell {
                target,
                subtype: kind,
                effect,
                velocity,
            }
        }
        Payload::Burst => {
            health = 1000;
            gravity = 65536;
            Flight::Mine {
                mode: u32::MAX,
                timer: i32::from(r.u16(amount + MINE_LIFETIME) as i16),
                radius: r.u16(amount + MINE_RADIUS),
                velocity: [0; 3],
            }
        }
        Payload::Mine { velocity, absolute } => {
            health = 20000;
            let lifetime = r.u16(amount + MINE_LIFETIME) as i16;
            let timer = countdown(lifetime, events.draw());
            // Only ordinary drops draw jitter. The draw precedes sampling
            // the owner's current velocity or the definition's launch rate.
            let mut velocity = velocity.unwrap_or([0; 3]);
            if !absolute {
                let speed = r.u32(launch.source + SPEED);
                let rate = if speed != 0 {
                    velocity = vector(r, launch.source + MOTION);
                    (speed << 8) as i32
                } else {
                    i32::from(r.u16(amount + 6) as i16)
                };
                velocity = velocity.map(|v| product(v, rate));
            }
            Flight::Mine {
                mode: spec.channel.into(),
                timer,
                radius: 0,
                velocity,
            }
        }
    };
    Projectile {
        origin: launch.origin,
        source,
        model,
        health,
        gravity,
        spec,
        flight,
    }
}

/// Camera selection affects the launch only. Restore the previous view
/// before handing the child to the scheduler, including nested effects.
pub fn debris(
    r: Records<'_>,
    events: &impl Events,
    model: u32,
    center: Vec3,
    actor: Actor,
) -> Projectile {
    let mut source = Source::capture(r, actor.key(), 9);
    source.flags = 9;
    let gravity = 0xa000;
    let player = r.u32(actor.key() + PLAYER_DATA);
    let previous = r.u32(VIEW);
    events.select_camera(r, r.u8(player + CAMERA_ID) as i8 as u32);
    let camera = r.u32(VIEW);
    let speed = 224 + (events.draw() & 15) as i32;
    let velocity = arc(r, speed, center, vector(r, camera), gravity);
    r.set_u32(VIEW, previous);
    Projectile {
        origin: center,
        source,
        model,
        health: 1,
        gravity,
        spec: Spec::default(),
        flight: Flight::Shell {
            target: 0,
            subtype: 0,
            effect: 0,
            velocity,
        },
    }
}

#[cfg(test)]
mod tests;
