//! An actor has three distinct names. Its key finds mutable storage. Its
//! runtime ID identifies this occupant, including temporary gameplay tags.
//! Its number is a 16-bit selector written by the mission author.
#![forbid(unsafe_code)]
use crate::effects::groups::Group;
use crate::records::Records;
use core::num::NonZeroU32;

pub mod active;
pub mod aiming;
pub mod capture;
pub mod center;
pub mod commands;
pub mod component;
pub mod deploy;
pub mod factory;
pub mod fields;
pub mod force;
/// Authored classes select a descriptor layout. The live handler below
/// can change independently after a pilot or a child is created.
pub mod class {
    pub const PLAYER: u8 = 1;
    pub const SHOT: u8 = 2;
    pub const BREAKUP: u8 = 4;
    pub const ANIMATED: u8 = 5;
    pub const SPLIT: u8 = 7;
    pub const TURRET: u8 = 8;
    pub const AIRCRAFT: u8 = 9;
    #[cfg(not(test))]
    pub const MOVING_SUPPORT: u8 = 10;
    pub const LINKED_MODEL: u8 = 11;
    pub const MINE: u8 = 15;
    pub const PLAYER_PROXY: u8 = 18;
    pub const CARRIER: u8 = 20;
    pub const COMPOUND_PART: u8 = 21;
    pub const REMAINS: u8 = 23;
    pub const SQUAD: u8 = 28;
    pub const VIDEO: u8 = 34;
    pub const CAPTURE: u8 = 36;
    pub const CAPTAIN: u8 = 37;
}

mod death;
pub mod grid;
/// Installed callbacks follow the live actor. A mission class, its
/// catalog index and this identity are independent. In particular a
/// player keeps its class after a campaign loss changes the handlers.
pub mod handler {
    pub const PLAYER: u32 = 1;
    pub const ANIMATED: u32 = 2;
    pub const AIMING: u32 = 3;
    pub const FLIGHT: u32 = 4;
    pub const MOVING_SUPPORT: u32 = 5;
    pub const LINKED_MODEL: u32 = 6;
    pub const FIXED_SUPPORT: u32 = 7;
    pub const CLASS_13: u32 = 8;
    pub const TRIGGER: u32 = 9;
    pub const PICKUP: u32 = 10;
    pub const CARRIER: u32 = 11;
    pub const PLATFORM: u32 = 12;
    pub const RIG: u32 = 13;
    pub const FIELD: u32 = 14;
    pub const SQUAD: u32 = 15;
    pub const TELEPORT: u32 = 16;
    pub const FORCE: u32 = 17;
    pub const SUPPLY_PAD: u32 = 18;
    pub const VIDEO: u32 = 19;
    pub const MARKER: u32 = 20;
    pub const STRATEGIST: u32 = 21;
    pub const ACTIVATION_CENTER: u32 = 22;
    pub const PLAYER_PROXY: u32 = 23;
    pub const COMPOUND_PART: u32 = 24;
    pub const SHOT: u32 = 25;
    pub const BREAKUP: u32 = 26;
    pub const SPLIT: u32 = 27;
    pub const MINE: u32 = 28;
    pub const REMAINS: u32 = 29;
    pub const LOST_PLAYER: u32 = 30;
    pub const LOST_PROXY: u32 = 31;
}
pub mod interactions;
pub mod messages;
pub mod mounted;
pub mod orders;
pub mod pairs;
pub mod parts;
pub mod patrol;
pub mod pickups;
pub mod pilots;
pub mod platforms;
pub mod props;
pub mod selection;
pub mod storage;
pub mod vehicle;
pub mod wreckage;

use crate::mission::State;

pub struct Schedule {
    last_issued: u32,
    tail: Option<Actor>,
    pub events: selection::Selection,
    pub retries: messages::Queue,
}

impl Schedule {
    const fn new() -> Self {
        Self {
            last_issued: 0,
            tail: None,
            events: selection::Selection::new(),
            retries: messages::Queue::new(),
        }
    }
}

pub struct Scheduler {
    state: State<Schedule>,
    pub(crate) active: active::List,
}

#[cfg(not(test))]
pub static SCHEDULER: Scheduler = Scheduler::new();

impl Scheduler {
    pub const fn new() -> Self {
        Self {
            state: State::new(Schedule::new()),
            active: active::List::new(),
        }
    }
    pub fn with<R>(&self, f: impl FnOnce(&mut Schedule) -> R) -> R {
        self.state.try_with(f).expect("nested actor state mutation")
    }

    /// Closing a window may discard the entire pool without a sweep.
    /// Forget the cached tail and all recipients without reading any page.
    pub fn discard(&self) {
        self.with(|s| *s = Schedule::new());
        self.active.reset();
    }

    pub fn begin(&self, r: Records<'_>) {
        self.discard();
        r.set_u32(HEAD, 0);
        self.active.set_limit(selection::capacity(r, false));
    }
}

pub const HEAD: u32 = 0x50e400;
pub const PLAYER_COUNT: u32 = 0x511f50;
pub const SESSION_MODE: u32 = 92;
pub const CAPTAIN: u32 = 0x511fd8;
pub const SESSION: u32 = 0x511f80;
pub const DELTA: u32 = 0x511f58;
pub const CLOCK: u32 = 0x511ee4;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Actor(NonZeroU32);

/// Who occupied a slot when work was scheduled. The full runtime ID can
/// change while the key stays put. Each queue owns its cancellation rules.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub(crate) struct ActorIdentity {
    actor: Actor,
    id: u32,
}

impl ActorIdentity {
    pub(crate) fn resolve(self, r: Records<'_>) -> Option<Actor> {
        (self.actor.id(r) == self.id).then_some(self.actor)
    }
}

impl Actor {
    pub fn at(key: u32) -> Option<Self> {
        NonZeroU32::new(key).map(Self)
    }
    pub fn key(self) -> u32 {
        self.0.get()
    }
    pub fn shape(self) -> crate::contacts::Shape {
        crate::contacts::Shape::at(self.key() + fields::MODEL)
    }
    /// Routed actors without a model use the current origin as their
    /// collision center. An animated model supplies its own frame offset.
    pub fn refresh_center(self, r: Records<'_>) {
        use crate::contacts::{CENTER, store_vector};
        let shape = self.shape();
        if r.u32(shape.key()) != 0 {
            shape.refresh_center(r);
        } else {
            store_vector(r, shape.key() + CENTER, self.position(r));
        }
    }
    pub fn shifts(self, r: Records<'_>) -> (u8, u8) {
        use crate::actors::fields::U_SHIFT;
        use crate::actors::fields::V_SHIFT;
        (r.u8(self.key() + U_SHIFT), r.u8(self.key() + V_SHIFT))
    }
    pub fn player_slot(self, r: Records<'_>) -> u8 {
        r.u8(r.u32(self.key() + pilots::BLOCK) + pilots::INDEX)
    }
    pub fn handler(self, r: Records<'_>) -> u32 {
        r.u32(self.key() + fields::HANDLER)
    }
    pub fn id(self, r: Records<'_>) -> u32 {
        r.u32(self.key() + fields::ID)
    }
    pub(crate) fn identity(self, r: Records<'_>) -> ActorIdentity {
        ActorIdentity {
            actor: self,
            id: self.id(r),
        }
    }
    pub fn number(self, r: Records<'_>) -> u16 {
        r.u16(self.key() + fields::NUMBER)
    }
    pub fn class(self, r: Records<'_>) -> u8 {
        r.u8(self.key() + fields::CLASS)
    }
    /// The two high bits describe how the hit arrived. Only zero before
    /// masking means that there was no source at all.
    fn killer_id(self, r: Records<'_>) -> Option<u32> {
        let source = r.u32(self.key() + fields::KILLER);
        (source != 0).then_some(source & 0x3fff_ffff)
    }
    pub fn killer(self, r: Records<'_>) -> Option<Self> {
        self.killer_id(r).and_then(|id| by_id(r, id))
    }
    pub fn team(self, r: Records<'_>) -> u8 {
        r.u8(self.key() + fields::TEAM)
    }
    pub fn position(self, r: Records<'_>) -> crate::geometry::Vec3 {
        crate::contacts::vector(r, self.key() + fields::POSITION)
    }
    /// Sky Captain compares this whole byte when classifying aircraft.
    pub fn damage_byte(self, r: Records<'_>) -> u8 {
        r.u8(self.key() + fields::DAMAGE_KIND)
    }
    /// Target priority and child actors use the authored kind alone.
    pub fn damage_kind(self, r: Records<'_>) -> u8 {
        self.damage_byte(r) & 15
    }
    /// The upper nibble accumulates channels 1 through 4. Channel zero
    /// is the default when none of those channels supplies an effect.
    pub fn impact_channels(self, r: Records<'_>) -> u8 {
        (self.damage_byte(r) >> 3) & 0x1e
    }
    pub fn clear_impact_channels(self, r: Records<'_>) {
        r.set_u8(self.key() + fields::DAMAGE_KIND, self.damage_kind(r));
    }
    pub fn add_impact_channels(self, r: Records<'_>, kind: u8) {
        let combined = self.damage_byte(r) | ((kind & !1) << 3);
        r.set_u8(self.key() + fields::DAMAGE_KIND, combined);
    }
    pub fn effect_selector(self, r: Records<'_>) -> u8 {
        r.u8(self.key() + fields::BANDS)
    }
    /// A selector eligible for automatic effects. Its row may be absent.
    pub(crate) fn effect_group(self, r: Records<'_>) -> Option<Group> {
        Group::automatic(self.effect_selector(r), self.flags(r))
    }
    pub fn max_health(self, r: Records<'_>) -> i16 {
        r.u16(self.key() + fields::MAX_HEALTH) as i16
    }
    pub fn health(self, r: Records<'_>) -> i16 {
        r.u16(self.key() + fields::HEALTH) as i16
    }
    pub fn flags(self, r: Records<'_>) -> u32 {
        r.u32(self.key() + fields::FLAGS)
    }
    pub fn set_flags(self, r: Records<'_>, value: u32) {
        r.set_u32(self.key() + fields::FLAGS, value)
    }
    pub fn next(self, r: Records<'_>) -> Option<Self> {
        Self::at(r.u32(self.key()))
    }
}

/// Walk the live list. Only read the successor on *resuming* after a
/// callback. A removal pass instead takes the old successor before unlinking.
pub fn roster(r: Records<'_>) -> impl Iterator<Item = Actor> {
    let mut previous: Option<Actor> = None;
    core::iter::from_fn(move || {
        previous = match previous {
            None => Actor::at(r.u32(HEAD)),
            Some(actor) => actor.next(r),
        };
        previous
    })
    .fuse()
}

pub fn by_id(r: Records<'_>, id: u32) -> Option<Actor> {
    roster(r).find(|a| a.id(r) == id)
}

pub fn by_number(r: Records<'_>, number: u32) -> Option<Actor> {
    roster(r).find(|a| u32::from(a.number(r)) == number)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    #[test]
    fn indirect_hits_keep_their_source_until_attribution() {
        fixture(0x500000, 0x10000, |r| {
            let victim = Actor::at(0x500100).unwrap();
            let source = Actor::at(0x500200).unwrap();
            r.set_u32(HEAD, source.key());
            assert!(victim.killer(r).is_none());
            r.set_u32(victim.key() + 140, 0x40000000);
            assert_eq!(victim.killer(r), Some(source));
            r.set_u32(source.key() + 8, 0x00400008);
            for tag in [0, 0x40000000, 0x80000000, 0xc0000000] {
                r.set_u32(victim.key() + 140, tag | 0x00400008);
                assert_eq!(victim.killer(r), Some(source));
            }
            r.set_u32(source.key() + 8, 8);
            assert!(victim.killer(r).is_none());
        });
    }

    #[test]
    fn lookups_keep_full_ids_and_unsigned_mission_numbers() {
        fixture(0x500000, 0x10000, |r| {
            let a = 0x500100;
            let b = 0x500200;
            r.set_u32(HEAD, a);
            r.set_u32(a, b);
            r.set_u32(a + 8, 0x80000042);
            r.set_u16(a + 20, 0xffff);
            r.set_u32(b + 8, 0x42);
            r.set_u16(b + 20, 0xffff);
            assert_eq!(by_id(r, 0x42), Actor::at(b));
            assert_eq!(by_id(r, 0x80000042), Actor::at(a));
            assert_eq!(by_number(r, 65535), Actor::at(a));
            assert_eq!(by_number(r, u32::MAX), None);
            r.set_u32(a + 8, 0);
            assert_eq!(by_id(r, 0), Actor::at(a));
        });
    }
}
