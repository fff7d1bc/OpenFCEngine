//! Shared prefix of a live actor. A mission descriptor, a player control
//! block and an actor are three different records. In particular, the
//! words following the event script belong to the individual handler.
//!
//! Use `Actor` methods for ordinary queries. Constructors, damage and the
//! script VM sometimes have to update individual fields in a specific
//! order, or address an actor that has yet to join the roster.
#![forbid(unsafe_code)]
use crate::contacts;

pub const HANDLER: u32 = 4;
pub const ID: u32 = 8;
pub const INBOX: u32 = 12;
pub const NUMBER: u32 = 20;
pub const CLASS: u32 = 22;
pub const GROUP: u32 = 23;
pub const TEAM: u32 = 24;
/// Low nibble is the authored kind. High nibble records impact channels.
pub const DAMAGE_KIND: u32 = 25;
pub const CONTACT_DAMAGE: u32 = 26;
pub const HEALTH: u32 = 28;
pub const MAX_HEALTH: u32 = 30;
/// A group selector, or a single effect ID when EXPLICIT_ID is set.
pub const BANDS: u32 = 32;
pub const CHANNEL: u32 = 33;
pub const VOICE: u32 = 34;
pub const MARKER: u32 = 35;
pub const FLAGS: u32 = 36;

// The contact shape is embedded. The collision center may be offset
// from the world origin by the animation currently playing on this actor.
pub const MODEL: u32 = 40;
pub const BASIS: u32 = MODEL + contacts::BASIS;
pub const FORWARD: u32 = BASIS + 24;
pub const POSITION: u32 = MODEL + contacts::ORIGIN;
pub const X: u32 = POSITION;
pub const Y: u32 = POSITION + 4;
pub const Z: u32 = POSITION + 8;
pub const CENTER: u32 = MODEL + contacts::CENTER;
pub const RADIUS: u32 = MODEL + contacts::RADIUS;
pub const DRAW_FLAGS: u32 = MODEL + contacts::DRAW_FLAGS;

pub const REMAINS: u32 = 116;
pub const DIRECTION: u32 = 120;
pub const SPEED: u32 = 132;
pub const NEAREST: u32 = 136;
pub const KILLER: u32 = 140;
pub const NEAREST_GAP: u32 = 144;
pub const U_SHIFT: u32 = 146;
pub const V_SHIFT: u32 = 147;
pub const HIT_SCRIPT: u32 = 148;
pub const RETIRE_SCRIPT: u32 = HIT_SCRIPT + 4;
pub const EVENT_SCRIPT: u32 = RETIRE_SCRIPT + 4;
