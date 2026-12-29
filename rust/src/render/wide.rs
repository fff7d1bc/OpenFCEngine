//! During the original draw, project each vertex once and compute two
//! clip masks. If the wider view needs the same pose, it can reuse the
//! original vertices, lights and normals. A second projection writes to
//! a private packet arena and uses the margin for its own clip decisions.
use crate::catalogue::models::POINT_CAPACITY;
use core::cell::Cell;

#[cfg(not(test))]
mod camera;
mod sort;
#[cfg(not(test))]
pub use camera::*;

pub(crate) const SIGN: u8 = 4;
pub(super) const MAX_PACKETS: u32 = 8192;
#[cfg(not(test))]
pub use crate::records::storage::DRAWING as BASE;
#[cfg(not(test))]
pub const BYTES: u32 = MAX_PACKETS * super::packet::BYTES;

// Original depth and attachment evidence travels with a camera until
// the shared HD decoder has resolved unit lighting and impact coverage.
const FLASHES: usize = 64;

#[derive(Clone, Copy)]
#[repr(C)]
pub(super) struct Surface {
    pub(super) model: u16,
    pub(super) depths: [i16; 4],
    pub(super) bias: i16,
    pub(super) attachment: u32,
    pub(super) unit: u8,
}
#[cfg(not(test))]
impl Surface {
    const EMPTY: Self = Self {
        model: 0,
        depths: [0; 4],
        bias: 0,
        attachment: 0,
        unit: 0,
    };
}

#[derive(Clone, Copy)]
#[repr(C)]
pub(super) struct Flash {
    pub(super) first: u32,
    pub(super) key: i32,
    pub(super) wedges: u32,
    pub(super) attachment: u32,
    pub(super) front: i32,
}
#[cfg(not(test))]
impl Flash {
    const EMPTY: Self = Self {
        first: 0,
        key: 0,
        wedges: 0,
        attachment: 0,
        front: 0,
    };
}

#[repr(C)]
pub struct Impacts {
    pub(super) base: u32,
    pub(super) count: u32,
    pub(super) flashes: [Flash; FLASHES],
    pub(super) faces: [Surface; MAX_PACKETS as usize],
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Target {
    pub first: u32,
    pub bytes: u32,
    pub capture: u32,
    pub margin: u32,
}

impl Target {
    pub fn projection_margin(self) -> u32 {
        if self.first == 0 { 0 } else { self.margin }
    }

    /// The auxiliary frustum widens only its horizontal bound. A negative
    /// magnitude indicates a fixed-point overflow in the source test.
    pub fn horizontal(self, side: i32, center: i32) -> Option<i32> {
        let margin = self.projection_margin();
        if margin == 0 {
            return Some(side);
        }
        Some(horizontal(u32::try_from(side).ok()?, center, margin))
    }
}

/// Scale just the magnitude tested against the left and right planes.
/// Packed coordinates fit the signed fixed-point calculation.
pub fn horizontal(side: u32, center: i32, margin: u32) -> i32 {
    if margin == 0 {
        return side as i32;
    }
    let half = center as u64;
    (u64::from(side) * half / (half + u64::from(margin))) as i32
}

/// Articulated parts may arrive in any order. Keep the displacement
/// from the original mask list. Never append by arrival order.
#[repr(C)]
pub struct Columns {
    clip: [Cell<u8>; POINT_CAPACITY as usize],
    captured: Cell<u32>,
}

impl Columns {
    pub fn claim(&self, offset: u32, count: u32) -> Option<&[Cell<u8>]> {
        if count == 0 {
            return None;
        }
        let end = offset.checked_add(count)?;
        let range = self.clip.get(offset as usize..end as usize)?;
        self.captured.set(self.captured.get().wrapping_add(count));
        Some(range)
    }
}

const _: () = {
    assert!(size_of::<Target>() == 16 && align_of::<Target>() == 4);
    assert!(size_of::<Columns>() == 260 && align_of::<Columns>() == 4);
};

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn only_a_private_arena_changes_the_game_clip() {
        for (center, margin) in [(640, 128), (640, 214), (1280, 256), (1280, 427)] {
            let original = Target {
                margin,
                ..Target::default()
            };
            let extra = Target {
                first: 0x70000000,
                ..original
            };
            assert_eq!(original.projection_margin(), 0);
            assert_eq!(original.horizontal(i32::MIN, center), Some(i32::MIN));
            assert_eq!(extra.horizontal(i32::MIN, center), None);
            for side in [0, 1, center, center + margin as i32, i32::MAX] {
                let expected =
                    i64::from(side) * i64::from(center) / i64::from(center + margin as i32);
                assert_eq!(extra.horizontal(side, center), Some(expected as i32));
                assert_eq!(original.horizontal(side, center), Some(side));
            }
        }
    }

    #[test]
    fn out_of_order_parts_claim_only_complete_ranges() {
        let columns = Columns {
            clip: core::array::from_fn(|_| Cell::new(0)),
            captured: Cell::new(0),
        };
        let end = columns.claim(252, 4).unwrap();
        let start = columns.claim(0, 252).unwrap();
        end[0].set(1);
        start[251].set(0xc0);
        for (offset, count) in [(255, 2), (256, 1), (u32::MAX, 2), (0, 0)] {
            assert!(columns.claim(offset, count).is_none());
        }
        assert_eq!(columns.clip[251].get(), 0xc0);
        assert_eq!(columns.clip[252].get(), 1);
        assert_eq!(columns.captured.get(), 256);
    }
}
