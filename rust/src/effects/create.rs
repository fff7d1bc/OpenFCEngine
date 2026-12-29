//! The definition tag selects both a constructor and the list that
//! receives the owner after this tick. The slot at 0x5b is unused.
use super::{METHOD, Storage, World, pose, request::Events};
use crate::{geometry::world_axes, pool::Route};

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(crate) enum Bucket {
    Sprite,
    Glow,
    Ring,
    Cloud,
    Pieces,
    Ribbon,
    Strand,
}

impl Bucket {
    pub(super) fn slot(self) -> u32 {
        super::ACTIVE + 4 * self as u32
    }
    pub(crate) fn first(self, r: crate::records::Records<'_>) -> u32 {
        r.u32(self.slot())
    }

    pub(super) fn from_tag(kind: u8) -> Option<Self> {
        Some(match kind {
            0x57 => Self::Ribbon,
            0x58 => Self::Strand,
            0x59 => Self::Glow,
            0x5a => Self::Pieces,
            0x5c => Self::Ring,
            0x5d => Self::Sprite,
            0x5e => Self::Cloud,
            _ => return None,
        })
    }
}

impl<H: Storage> World<'_, H> {
    fn create_pieces(&self, def: u32) -> u32 {
        let r = self.r;
        let owner = self.host.allocate(136, Route::High);
        if owner == 0 {
            return 0;
        }
        pose::initialize(r, owner, def);
        for i in (0..8).step_by(2) {
            r.set_u16(owner + 102 + i, r.u16(def + 56 + i));
        }
        let yaw = i32::from(r.u16(def + 64) as i16);
        let pitch = i32::from(r.u16(def + 66) as i16);
        for (i, axis) in world_axes(r, yaw, -pitch, 0)[2].into_iter().enumerate() {
            r.set_u16(owner + 112 + 2 * i as u32, (axis >> 4) as u16);
        }
        r.set_u16(owner + 118, r.u16(def + 68));
        r.set_u16(owner + 120, r.u16(def + 70));
        r.set_u8(owner + 124, r.u8(def + 72));
        r.set_u32(owner + METHOD, 4);
        r.set_u8(owner + 100, r.u8(def + 52));
        r.set_u8(owner + 101, r.u8(def + 53));
        r.set_u8(owner + 122, r.u8(def + 54));
        let flags = r.u8(def + 74);
        r.set_u8(owner + 123, flags);
        let time = r.u8(def + 73).min(50);
        r.set_u8(owner + 125, time);
        r.set_u16(owner + 10, if flags & 8 != 0 { 20 } else { time.into() });
        r.set_u16(owner + 8, 0);
        owner
    }

    fn create_strand_owner(&self, def: u32) -> u32 {
        let r = self.r;
        let owner = self.host.allocate(104, Route::High);
        if owner == 0 {
            return 0;
        }
        pose::initialize(r, owner, def);
        r.set_u32(owner + METHOD, 6);
        r.set_u32(owner + 100, 0);
        let interval = r.u16(def + 56);
        r.set_u8(def + 74, r.u8(def + 74) | 16);
        r.set_u16(owner + 10, interval.wrapping_mul(r.u16(def + 54)));
        r.set_u16(owner + 8, 0);
        owner
    }
}

impl<H: Events> World<'_, H> {
    pub(super) fn create_effect(&self, def: u32) -> u32 {
        let Some(bucket) = Bucket::from_tag(self.r.u8(def + 4)) else {
            return 0;
        };
        match bucket {
            Bucket::Sprite => self.host.sprite(def),
            Bucket::Glow => self.host.glow(def),
            Bucket::Ring => self.create_ring(def),
            Bucket::Cloud => self.host.cloud(def),
            Bucket::Pieces => self.create_pieces(def),
            Bucket::Ribbon => self.host.ribbon(def),
            Bucket::Strand => self.create_strand_owner(def),
        }
    }
}
