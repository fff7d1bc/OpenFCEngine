//! Press history belongs to the pilot or pause record. Controller adapters
//! can translate a published input word without any mission storage.
use crate::records::Records;

/// A mask and a state word in a pilot or pause record. Bind once and
/// read the stored mask on every sample, including after a callback.
#[derive(Clone, Copy)]
pub(crate) struct Latch {
    offset: u32,
    mask: u32,
}

impl Latch {
    const PRESSED: u32 = 0;
    const RELEASING: u32 = 1;
    const RELEASED: u32 = 2;
    const HELD: u32 = 3;

    pub const fn new(offset: u32, mask: u32) -> Self {
        Self { offset, mask }
    }

    pub fn address(self, base: u32) -> u32 {
        base + self.offset
    }

    pub fn bind(self, r: Records<'_>, base: u32) {
        let key = self.address(base);
        r.set_u32(key, self.mask);
        r.set_u32(key + 4, Self::RELEASED);
    }

    pub fn state(self, r: Records<'_>, base: u32) -> u32 {
        r.u32(self.address(base) + 4)
    }

    pub fn pressed(self, r: Records<'_>, base: u32) -> bool {
        self.state(r, base) == Self::PRESSED
    }

    /// Consume the press without replacing a mask set by the last callback.
    pub fn mark_held(self, r: Records<'_>, base: u32) {
        r.set_u32(self.address(base) + 4, Self::HELD);
    }

    pub fn sample(self, r: Records<'_>, base: u32, actions: u32) {
        Self::sample_at(r, actions, self.address(base));
    }

    /// The weapon callback receives the resolved address. A tap rearms on
    /// release. A held button needs two up samples for another fresh press.
    pub fn sample_at(r: Records<'_>, actions: u32, key: u32) {
        let down = actions & r.u32(key) != 0;
        let next = match (down, r.u32(key + 4)) {
            (true, Self::RELEASED) => Self::PRESSED,
            (true, _) => Self::HELD,
            (false, Self::HELD) => Self::RELEASING,
            (false, Self::RELEASED) => return,
            (false, _) => Self::RELEASED,
        };
        r.set_u32(key + 4, next);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::input::Actions;

    #[test]
    fn tap_and_hold_rearm_on_different_samples() {
        crate::records::fixture(0x500000, 32, |r| {
            let base = 0x500000;
            let button = Latch::new(8, Actions::CAMERA);
            button.bind(r, base);
            let tap = Actions::CAMERA;
            let sample = |actions| {
                button.sample(r, base, actions);
                button.state(r, base)
            };
            assert_eq!([0, tap, 0, tap].map(sample), [2, 0, 2, 0]);
            assert_eq!([tap, 0, tap, 0, 0, tap].map(sample), [3, 1, 3, 1, 2, 0]);
            r.set_u32(button.address(base), Actions::MAP);
            assert_eq!([0, tap, Actions::MAP].map(sample), [2, 2, 0]);
        });
    }
}
