//! The handler fixes the layout at launch. A shot can change mode and
//! subtype without becoming a shell or mine. Their fields overlap.
use super::{Actor, Records};

/// Offsets of a pointer and its saved identity. The target's ID comes
/// before its pointer, while the source's ID comes after. Contact filters
/// use the pointer alone. Tracking must also verify the occupant.
#[derive(Clone, Copy)]
pub struct Link {
    pub key: u32,
    pub id: u32,
}

impl Link {
    pub fn resolve(self, r: Records<'_>, actor: Actor) -> Option<Actor> {
        let candidate = Actor::at(r.u32(actor.key() + self.key))?;
        (candidate.id(r) == r.u32(actor.key() + self.id)).then_some(candidate)
    }

    /// A vanished owner loses its pointer but leaves its saved ID alone.
    pub fn refresh_owner(self, r: Records<'_>, actor: Actor) -> Option<Actor> {
        let owner = self.resolve(r, actor);
        if owner.is_none() {
            r.set_u32(actor.key() + self.key, 0);
        }
        owner
    }
}

// Shots and mines store the source here. A shell keeps its source's
// original center in the same space and its owner link eight bytes earlier.
pub const SOURCE: Link = Link { key: 200, id: 204 };
// Shells and mines share a velocity vector. A guided shot starts with
// three signed coarse coordinates and a range instead.
pub const VELOCITY: u32 = 160;

pub mod shot {
    use super::Link;

    pub const CHILD_EFFECT: u32 = 115;
    pub const ORIGIN: u32 = 160;
    pub const RANGE: u32 = 166;
    pub const PREVIOUS: u32 = 168;
    pub const BANK: u32 = 180;
    pub const TARGET: Link = Link { key: 196, id: 192 };
    pub const BLAST: u32 = 208;
    pub const ACCELERATION: u32 = 210;
    pub const NOMINAL: u32 = 212;
    pub const SPIN: u32 = 214;
    pub const OPERAND: u32 = 216;
    pub const TIMER: u32 = 218;
    pub const SUBTYPE: u32 = 220;
    pub const SELECTOR: u32 = 221;
    pub const MODE: u32 = 224;
    pub const OPTIONS: u32 = 228;
    pub const ANIMATION: u32 = 232;

    pub const RISING_SHOT: u8 = 19;
    pub const FIELD_SHOT: u8 = 21;
    pub const GUIDANCE_TICKS: u16 = 1500;

    pub const STRAIGHT: u32 = 0;
    pub const TRACK: u32 = 1;
    pub const RISE: u32 = 2;
    pub const BIASED: u32 = 3;
    pub const REACQUIRE: u32 = 4;
}

pub mod shell {
    use super::Link;

    pub const GRAVITY: u32 = 172;
    pub const BLAST: u32 = 176;
    pub const SUBTYPE: u32 = 180;
    pub const EFFECT: u32 = 181;
    pub const TARGET: Link = Link { key: 188, id: 184 };
    pub const SOURCE: Link = Link { key: 192, id: 196 };
    pub const SOURCE_CENTER: u32 = 200;

    pub const PARENT: u8 = 20;
}

pub mod mine {
    pub const PREVIOUS: u32 = 172;
    pub const GRAVITY: u32 = 184;
    pub const BLAST: u32 = 188;
    pub const MODE: u32 = 192;
    pub const REMAINING: u32 = 196;
    pub const STATE: u32 = 208;
    pub const ANGLE: u32 = 209;
    pub const RADIUS: u32 = 210;
}
