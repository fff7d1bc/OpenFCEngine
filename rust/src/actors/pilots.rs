//! The pilot controls the mech. Its visible body is a separate actor.
//! They share impact damage, but a direct packet sent to the proxy does
//! nothing. Campaign loss leaves only release enabled on either handler.
use super::{Actor, messages::Method};
use crate::records::Records;

// On the player's actor. A proxy has OWNER in place of its own pilot.
pub const BLOCK: u32 = 172;
#[cfg(not(any(test, feature = "module-tests")))]
pub const WEAPON_IDS: u32 = 144;
pub const HEADING: u32 = 176;
pub const OWNER: u32 = 180;
#[cfg(not(test))]
pub const MOVE_REMAINDER: u32 = 182;
#[cfg(not(test))]
pub const POSE_REMAINDER: u32 = 183;
pub const SUPPORT: u32 = 196;
pub const PROXY: u32 = 220;

// On the separate control block. An address match alone does not make
// the current target valid. Reusing the slot gives it a new ID.
pub const ACTIONS: u32 = 48;
pub const TARGET_ID: u32 = 104;
pub const TARGET: u32 = 108;
pub const EXCLUDE: u32 = 112;
pub const GRANT: u32 = 160;
pub const FEEDBACK: u32 = 162;
pub const CAMERA_ID: u32 = 172;
pub const FORM: u32 = 173;
pub const BLEND: u32 = 188;
pub const CHANGING: u32 = 192;
pub const INDEX: u32 = 193;
pub const SHAKE: u32 = 208;
pub const JUMP_FLAGS: u32 = 223;
pub const MUZZLE: u32 = 764;
pub const MAP_OPEN: u32 = 784;
pub const MAP_GATE: u32 = 786;
pub const RESPAWN: u32 = 792;
pub const IMPACT_TIME: u32 = 794;
pub const BLINK: u32 = 804;
pub const SHIELD: u32 = 806;

/// One observation of the pilot's occupied target slot. Cycling needs only
/// the key. Tracking can reject the flags before checking the saved ID.
pub(crate) struct TargetLock {
    block: u32,
    pub(crate) target: Actor,
}

impl TargetLock {
    pub(crate) fn read(r: Records<'_>, block: u32) -> Option<Self> {
        let target = Actor::at(r.u32(block + TARGET))?;
        Some(Self { block, target })
    }

    pub(crate) fn save(r: Records<'_>, block: u32, target: Actor) {
        r.set_u32(block + TARGET, target.key());
        r.set_u32(block + TARGET_ID, target.id(r));
    }

    pub(crate) fn is_current(&self, r: Records<'_>) -> bool {
        self.target.id(r) == r.u32(self.block + TARGET_ID)
    }

    /// Loss leaves the saved ID and cycling exclusion for the next search.
    pub(crate) fn clear(self, r: Records<'_>) {
        r.set_u32(self.block + TARGET, 0);
    }
}

/// These independent clocks can overshoot zero. A negative signed
/// remainder means the effect has expired.
pub fn blinking(r: Records<'_>, block: u32) -> bool {
    r.u16(block + BLINK) as i16 > 0
}

pub fn shielded(r: Records<'_>, block: u32) -> bool {
    r.u16(block + SHIELD) as i16 > 0
}

/// A callback can change the next sample, so only the layout lives here.
pub(crate) mod buttons {
    use crate::input::{Actions, Latch};

    pub const TARGET: Latch = Latch::new(52, Actions::TARGET);
    pub const USE: Latch = Latch::new(60, Actions::USE);
    pub const CAMERA: Latch = Latch::new(68, Actions::CAMERA);
    pub const SPECIAL: Latch = Latch::new(76, Actions::SPECIAL);
    pub const MAP: Latch = Latch::new(796, Actions::MAP);
}

pub fn use_pressed(r: Records<'_>, pilot: Actor) -> bool {
    buttons::USE.pressed(r, r.u32(pilot.key() + BLOCK))
}

pub fn can_touch(r: Records<'_>, pilot: Actor, other: u32) -> bool {
    r.u32(pilot.key() + SUPPORT) != other && r.u32(pilot.key() + PROXY) != other
}

pub fn owner(r: Records<'_>, proxy: Actor) -> u32 {
    r.u32(proxy.key() + OWNER)
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Action {
    Size(u32),
    Initialize,
    Tick,
    Down,
    Release,
    Damage,
    Query,
    Draw,
    Stop,
    Ignore,
    Common,
}

pub fn pilot(method: Method) -> Action {
    match method {
        Method::Size => Action::Size(244),
        Method::Init => Action::Initialize,
        Method::Draw => Action::Ignore,
        Method::Death => Action::Down,
        Method::Release => Action::Release,
        Method::Tick => Action::Tick,
        Method::Query => Action::Query,
        Method::Packet | Method::Contact | Method::Impact => Action::Damage,
        _ => Action::Common,
    }
}

pub fn proxy(method: Method) -> Action {
    match method {
        Method::Size => Action::Size(184),
        Method::Init => Action::Initialize,
        Method::Draw => Action::Draw,
        Method::Death => Action::Stop,
        Method::Tick | Method::Packet => Action::Ignore,
        Method::Query => Action::Query,
        Method::Contact | Method::Impact => Action::Damage,
        _ => Action::Common,
    }
}

#[cfg(test)]
mod tests {
    use super::{Action::*, *};
    #[test]
    fn both_halves_route_the_full_method_range() {
        let expected = [
            (Size(244), Size(184)),
            (Initialize, Initialize),
            (Ignore, Draw),
            (Down, Stop),
            (Release, Common),
            (Tick, Ignore),
            (Common, Common),
            (Common, Common),
            (Damage, Ignore),
            (Query, Query),
            (Damage, Damage),
            (Common, Common),
            (Common, Common),
            (Damage, Damage),
        ];
        for word in (0..=u16::MAX as u32).chain([u32::MAX]) {
            let pair = expected
                .get(word.wrapping_sub(1) as usize)
                .copied()
                .unwrap_or((Common, Common));
            let method = Method::from(word);
            assert_eq!((pilot(method), proxy(method)), pair, "method {word}");
        }
    }
}
