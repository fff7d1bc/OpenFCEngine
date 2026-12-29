//! Some inert wrecks carry a tag from earlier in the current tick.
//! Recordings and patrol contacts can observe this byte in the team field.
use super::handler;
use crate::mission::State;

const PROP: u32 = 0x1000;
const UNTIMED: u32 = 0x800;

pub fn duration(flags: u32) -> Option<u32> {
    if flags & PROP == 0 {
        None
    } else if flags & UNTIMED != 0 {
        Some(u32::MAX)
    } else {
        Some(18000)
    }
}

/// Either descriptor rejects hits, which also sets the common end guard.
/// The flag source can change during an unsuccessful prop request.
pub fn descriptor(flags: u32) -> u32 {
    if flags & PROP != 0 { 213 } else { 209 }
}

#[derive(Clone, Copy, Default)]
struct Samples {
    part: u32,
    effect: u8,
    movement: u8,
    retirement: u8,
}

/// Each operation ends before any effect callback or script starts.
/// A nested callback can therefore supply a new sample within the tick.
pub struct Tick(State<Samples>);

#[cfg(not(test))]
pub static CURRENT: Tick = Tick::new();

impl Tick {
    pub const fn new() -> Self {
        Self(State::new(Samples {
            part: 0,
            effect: 0,
            movement: 0,
            retirement: 0,
        }))
    }
    fn with<R>(&self, f: impl FnOnce(&mut Samples) -> R) -> R {
        self.0.try_with(f).expect("nested wreckage samples")
    }
    pub fn clear(&self) {
        self.with(|s| *s = Samples::default());
    }
    pub fn motion(&self, value: u32) {
        self.with(|s| s.movement = value as u8);
    }
    pub fn rotation(&self, basis: u32, yaw: u32, pitch: u32, roll: u32) {
        // A yaw-only turn leaves the basis key. Sampling either other
        // axis leaves pitch. A whole revolution changes no sample.
        if (pitch | roll) & 4095 != 0 {
            self.motion(pitch);
        } else if yaw & 4095 != 0 {
            self.motion(basis);
        }
    }
    pub fn script(&self, mode: u32) {
        self.with(|s| s.retirement = mode as u8);
        #[cfg(all(feature = "module-tests", not(test)))]
        crate::module_tests::wreckage::script(mode);
    }
    pub fn impact(&self, part: u32, effect: u8) {
        self.with(|s| {
            s.part = part;
            s.effect = effect;
        });
        #[cfg(all(feature = "module-tests", not(test)))]
        crate::module_tests::wreckage::impact(part, effect);
    }
    pub fn tag(&self, kind: u32, impact: bool, part: u32, view_x: u32) -> u8 {
        if impact {
            return 0;
        }
        self.with(|s| match kind {
            handler::AIMING => s.retirement,
            handler::CARRIER if part != 0 && part == s.part => s.effect,
            handler::LINKED_MODEL => s.movement,
            handler::RIG => view_x as u8,
            _ => 0,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use handler::{AIMING, ANIMATED, CARRIER, LINKED_MODEL, RIG};

    #[test]
    fn only_the_two_prop_bits_control_the_duration_and_fallback() {
        let durations = [None, None, Some(18000), Some(u32::MAX)];
        for low in 0..=u16::MAX {
            let option = usize::from((low >> 11) & 3);
            for upper in [0, 0xffff_0000] {
                let flags = upper | u32::from(low);
                assert_eq!(duration(flags), durations[option]);
                assert_eq!(descriptor(flags), [209, 209, 213, 213][option]);
                assert_ne!(descriptor(flags) & crate::damage::REJECT, 0);
            }
        }
    }

    #[test]
    fn an_identity_turn_leaves_the_previous_motion_untouched() {
        let tick = Tick::new();
        for (axes, want) in [73, 32, 92, 92, 0, 0, 92, 92].into_iter().enumerate() {
            let yaw = if axes & 1 != 0 { 3063 } else { 4096 };
            let pitch = if axes & 2 != 0 { 92 } else { 4096 };
            let roll = if axes & 4 != 0 { 512 } else { 4096 };
            tick.motion(73);
            tick.rotation(0x120, yaw, pitch, roll);
            assert_eq!(tick.tag(LINKED_MODEL, false, 0, 0), want);
        }
    }

    #[test]
    fn independent_tags_reset_each_tick_and_a_local_impact_overrides_them() {
        let tick = Tick::new();
        for byte in 0..=u8::MAX {
            tick.clear();
            let tag = |kind| tick.tag(kind, false, 41, 0x200 + u32::from(byte));
            for kind in [LINKED_MODEL, CARRIER, AIMING] {
                assert_eq!(tag(kind), 0);
            }
            tick.motion(0x10000 + u32::from(byte));
            tick.impact(41, 255 - byte);
            tick.script(1);
            assert_eq!(tag(LINKED_MODEL), byte);
            assert_eq!(tag(AIMING), 1);
            assert_eq!(tag(CARRIER), 255 - byte);
            assert_eq!(tag(RIG), byte);
            assert_eq!(tag(ANIMATED), 0);
            assert_eq!(tick.tag(CARRIER, false, 42, 0), 0);
            for kind in [LINKED_MODEL, CARRIER, RIG, AIMING] {
                assert_eq!(tick.tag(kind, true, 41, u32::from(byte)), 0);
            }
            tick.motion(16);
            assert_eq!(tag(AIMING), 1);
            tick.script(0);
            assert_eq!(tag(AIMING), 0);
            assert_eq!(tag(LINKED_MODEL), 16);
            assert_eq!(tag(CARRIER), 255 - byte);
            tick.impact(0, 177);
            assert_eq!(tick.tag(CARRIER, false, 0, 0), 0);
        }
    }
}
