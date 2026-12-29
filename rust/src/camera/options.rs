//! Camera cycling, including both region-only Crowd Control views.
use super::{Actor, Host, Records, half, latch};
use crate::actors::fields;
use crate::actors::pilots::{ACTIONS, INDEX};

const CAMERA_BUTTON: u32 = 68;
const MODE: u32 = 164;
const MAP_OPEN: u32 = 784;
use crate::mission::phase::{PHASE, PLAY};
const CROWD: u8 = 5;
const COUNT: u8 = 7;

pub use crate::profile::settings::Camera as Options;

/// A script may select a profile outside the ordinary cycle. The notice
/// follows that raw mode and expires when the signed countdown reaches zero.
pub fn notice(r: Records<'_>, pilot: u32) -> Option<u8> {
    (half(r, pilot + super::HOLD) > 0).then(|| r.u8(pilot + MODE))
}

impl Options {
    pub(super) const COUNT: u8 = COUNT;
    pub(crate) const REMEMBER: u8 = Self::COUNT;
    const ALL: u8 = (1 << COUNT) - 1;

    fn load(host: &mut impl Host, index: u8) -> Self {
        if index < 2 {
            let options = host.options(index);
            if options.valid() {
                return options;
            }
        }
        Self::ORIGINAL
    }

    fn custom(host: &mut impl Host) -> bool {
        (0..2).any(|i| {
            let entry = Self::load(host, i);
            entry.cycle != Self::ALL || entry.start == Self::REMEMBER || entry.mission == 0
        })
    }

    fn outside(self) -> u8 {
        (0..CROWD).find(|&m| self.includes(m)).unwrap_or(0)
    }

    fn includes(self, mode: u8) -> bool {
        mode < COUNT && self.cycle & (1 << mode) != 0
    }

    fn next(self, mut current: u8) -> u8 {
        if self.cycle == Self::ALL {
            // A script can use a profile beyond the seven normal views.
            let next = current.wrapping_add(1);
            return if next == COUNT { 0 } else { next };
        }
        for _ in 0..COUNT {
            current = if current >= COUNT - 1 { 0 } else { current + 1 };
            if self.includes(current) {
                return current;
            }
        }
        0
    }
}

fn change(r: Records<'_>, pilot: u32, mode: u8) {
    r.set_u8(pilot + MODE, mode);
    super::reset(r, pilot);
    r.set_u16(pilot + super::HOLD, 900);
}

/// Keep the chosen mode in the player record even when its region has
/// not loaded yet. The initial pose uses the first unrestricted view.
pub fn opening(r: Records<'_>, host: &mut impl Host, pilot: u32, index: u8) -> u8 {
    let options = Options::load(host, index);
    let mode = if options.start == Options::REMEMBER {
        options.last
    } else {
        options.start
    };
    r.set_u8(pilot + MODE, mode);
    r.set_u16(pilot + super::RISE, 0);
    r.set_u16(pilot + super::HOLD, 900);
    if mode < CROWD {
        mode
    } else {
        options.outside()
    }
}

pub fn request(r: Records<'_>, host: &mut impl Host, pilot: u32, mode: u8) {
    if Options::custom(host) && Options::load(host, r.u8(pilot + INDEX)).mission == 0 {
        return;
    }
    change(r, pilot, mode);
}

fn inside(r: Records<'_>, body: Actor) -> bool {
    use crate::regions::HEAD as REGIONS;
    const CAMERA: u8 = 0x40;
    let margin = body.shape().volume_radius(r);
    let mut region = r.u32(REGIONS);
    while region != 0 {
        // A disabled collision trigger can still control the camera.
        if r.u8(region + 20) & CAMERA != 0
            && [0, 4].into_iter().all(|offset| {
                let at = r.u32(body.key() + fields::POSITION + 2 * offset) as i32;
                contains(
                    at,
                    half(r, region + offset),
                    half(r, region + 12 + offset),
                    margin,
                )
            })
        {
            return true;
        }
        region = r.u32(region + 36);
    }
    false
}

fn contains(position: i32, center: i32, half: i32, margin: i32) -> bool {
    // The camera accepts the boundary. Compare the signed gap directly
    // because subtracting the extent first could wrap the sign.
    let gap = position
        .wrapping_sub(center << 8)
        .wrapping_abs()
        .wrapping_sub(margin);
    gap <= half << 4
}

pub(super) fn mode(r: Records<'_>, host: &mut impl Host, body: Actor, pilot: u32) -> u8 {
    latch(r, r.u32(pilot + ACTIONS), pilot + CAMERA_BUTTON);
    let manual = r.u32(pilot + CAMERA_BUTTON + 4) == 0 && r.u8(pilot + MAP_OPEN) == 0;
    let index = r.u8(pilot + INDEX);
    let mut mode = r.u8(pilot + MODE);
    let mut options = Options::ORIGINAL;
    if manual {
        if Options::custom(host) {
            options = Options::load(host, index);
        }
        mode = options.next(mode);
        change(r, pilot, mode);
    }
    if (CROWD..COUNT).contains(&mode) && !inside(r, body) {
        if !manual && Options::custom(host) {
            options = Options::load(host, index);
        }
        mode = options.outside();
        r.set_u8(pilot + MODE, mode);
    }
    if manual
        && options.start == Options::REMEMBER
        && mode != options.last
        && options.includes(mode)
        && r.u32(PHASE) == PLAY
    {
        host.remember(index, mode);
    }
    mode
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn notice_uses_each_pilots_signed_timer_and_scripted_mode() {
        crate::records::fixture(0x490000, 4096, |r| {
            let first = 0x490000;
            let second = first + 1024;
            r.set_u8(first + MODE, 8);
            r.set_u8(second + MODE, 4);
            r.set_u16(second + crate::camera::HOLD, 1);
            for left in [i16::MIN, -1, 0, 1, i16::MAX] {
                r.set_u16(first + crate::camera::HOLD, left as u16);
                assert_eq!(notice(r, first), (left > 0).then_some(8));
                assert_eq!(notice(r, second), Some(4));
            }
        });
    }

    #[test]
    fn every_button_list_wraps_in_ascending_order_even_from_a_scripted_view() {
        for cycle in 1..=Options::ALL {
            let options = Options {
                cycle,
                ..Options::ORIGINAL
            };
            let modes: Vec<_> = (0..COUNT).filter(|m| cycle & (1 << m) != 0).collect();
            let first = modes[0];
            assert_eq!(options.outside(), if first < CROWD { first } else { 0 });
            for current in 0..COUNT {
                let expected = modes
                    .iter()
                    .copied()
                    .find(|&m| m > current)
                    .unwrap_or(modes[0]);
                assert_eq!(options.next(current), expected);
            }
        }
        assert_eq!(Options::ORIGINAL.next(8), 9);
    }
    #[test]
    fn region_edges_compare_signed_gaps_without_subtracting_extent() {
        for delta in -1..=1 {
            for sign in [-1, 1] {
                assert_eq!(
                    contains(3 * 256 + sign * (2 * 16 + 5 + delta), 3, 2, 5),
                    delta <= 0
                );
            }
        }
        assert!(contains(i32::MIN, 0, 1, 0));
        assert!(!contains(i32::MAX, 0, -1, 0));
    }
}
