//! A chain follows its owner across trigger presses. Refreshing the
//! recipient preserves the first origin, basis and impact parameters.
use super::*;
use crate::{
    contacts::{self, Shape},
    geometry::{Basis, coarse_cross, normalize},
    weapons::{self, Prediction, launch},
};

const DURATION: u32 = 150;
const IMPACT_KIND: u32 = 43;
const CHAIN_ATTACHMENT: u32 = 9;

impl Shot {
    fn basis(&self, r: Records<'_>, origin: Vec3) -> Basis {
        let Some(target) = Actor::at(self.target) else {
            return contacts::basis(r, self.model + contacts::BASIS);
        };
        let config = self.amount - weapons::AMOUNT;
        let rate = weapons::world(r.u16(config + weapons::RATE));
        let forward = if rate > 0 {
            launch::lead(
                r,
                Prediction {
                    origin,
                    point: target.shape().center(r),
                    direction: vector(r, target.key() + MOTION),
                    speed: rate,
                    reach: weapons::world(r.u16(config + weapons::REACH)),
                    motion: r.u32(target.key() + SPEED) as i32,
                },
            )
        } else {
            normalize(r, delta(target.shape().center(r), origin))
        };
        let side = normalize(r, [forward[2], 0, forward[0].wrapping_neg()]);
        [side, coarse_cross(forward, side), forward]
    }

    fn create_chain(&self, r: Records<'_>, host: &mut impl Host) -> Option<u32> {
        if self.model == 0 || self.socket >= 128 {
            return None;
        }
        let node = host.take(r, CHAINS);
        if node == 0 {
            return None;
        }
        let origin = Shape::at(self.model).socket(r, self.socket.into());
        store(r, node + ORIGIN, origin);
        let mut data = weapons::placement(origin, 12);
        for (out, axis) in data[7..16]
            .iter_mut()
            .zip(self.basis(r, origin).into_iter().flatten())
        {
            *out = axis as u32;
        }

        // Resolve both mode writes separately. The source bank and code
        // live in the same mutable image as the mode table.
        let id = self.amount + 15;
        let slot = mode(r, bank(r, self.source), id);
        r.set_u8(slot, r.u8(slot) & !4);
        let player = bank(r, self.source);
        mark(r, mode(r, player, id), 1);
        r.set_u32(node + 36, CHAIN_ATTACHMENT);
        r.set_u32(node + HANDLER, node);
        if host.request(0, r.u8(id), Some(&data), player, node + HANDLER) == 0 {
            r.set_u8(node + CHAIN_FLAGS, RELEASE);
            return None;
        }
        r.set_u8(node + IMPACT_KIND, r.u8(self.amount + 19));
        r.set_u16(node + AMOUNT, r.u16(self.amount));
        r.set_u32(node + SOURCE, self.source);
        let effect = r.u8(self.amount + 14);
        r.set_u8(node + CHAIN_FLAGS, 0);
        r.set_u8(node + EFFECT, effect);
        r.set_u8(node + TARGET_COUNT, 0);
        if let Some(source) = Actor::at(self.source) {
            r.set_u32(node + 20, source.id(r));
        }
        r.set_u8(node + WALL_WAIT, 0);
        Some(node)
    }

    pub fn chain(self, r: Records<'_>, host: &mut impl Host) {
        let mut node = r.u32(CHAINS + 4);
        while node != 0 {
            if r.u32(node + SOURCE) == self.source && r.u8(node + CHAIN_FLAGS) & ENDING == 0 {
                break;
            }
            node = r.u32(node);
        }
        if node == 0 {
            let Some(new) = self.create_chain(r, host) else {
                return;
            };
            node = new;
        }
        r.set_u32(node + REMAINING, DURATION);
        set_target(r, node, self.target);
    }
}
