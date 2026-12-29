//! Cact and Csfx install two definition banks and one shared aggregate
//! table. A placed effect still queues each instance of a reused definition.
use super::{DEFINITIONS, Storage, World, bank_offset, control};
use crate::{contacts::vector, geometry::world_axes, pool::Route};

pub(crate) const AGGREGATES: u32 = 0x4a0f70;

impl<H: Storage> World<'_, H> {
    fn place_definition(&self, def: u32, id: u8, bank: u32) -> bool {
        let r = self.r;
        let placement = self.host.allocate(76, Route::Low);
        if placement == 0 {
            return false;
        }
        r.set_u8(placement + 73, 4);
        let half = |offset| i32::from(r.u16(def + offset) as i16);
        let (yaw, pitch, distance) = (half(24), half(26), half(28));
        let axis = world_axes(r, yaw, -pitch, 0)[2];
        let mut point = vector(r, def + 8);
        // Measure the floor at the authored point before displacing it.
        point[1] = self.host.floor(point);
        for i in 0..3 {
            let offset = (axis[i] >> 4).wrapping_mul(distance) >> 8;
            r.set_u32(
                placement + 16 + 4 * i as u32,
                point[i].wrapping_add(offset) as u32,
            );
        }
        self.queue_nearby(id, bank, 0, placement);
        true
    }

    pub fn register(&self, def: u32, bytes: u32, bank: u32) -> bool {
        let r = self.r;
        let id = r.u8(def + 20);
        let slot = DEFINITIONS.wrapping_add(bank_offset(bank, id));
        let previous = r.u32(slot);
        if r.u8(def + 50) & 1 != 0 {
            if !self.place_definition(def, id, bank) {
                return false;
            }
            if previous != 0 && r.u8(previous + 50) & 1 != 0 {
                return true;
            }
        }
        let copy = self.host.allocate(bytes, Route::Low);
        if copy == 0 {
            return false;
        }
        r.copy(def, copy, bytes as usize);
        r.set_u8(control(bank, id), 0);
        if previous != 0 {
            self.host.free(previous);
        }
        if r.u16(copy + 40) == 1 || r.u16(copy + 42) as i16 <= 0 {
            r.set_u16(copy + 42, 0);
            r.set_u16(copy + 40, u16::MAX);
        }
        r.set_u32(slot, copy);
        true
    }

    pub fn register_aggregate(&self, def: u32) -> bool {
        let r = self.r;
        let slot = AGGREGATES + 4 * u32::from(r.u8(def + 20));
        let previous = r.u32(slot);
        // Unlike a definition, release the previous group before trying
        // to allocate its replacement. Failure leaves an empty slot.
        if previous != 0 {
            self.host.free(previous);
        }
        let group = self.host.allocate(28, Route::Low);
        r.set_u32(slot, group);
        if group == 0 {
            return false;
        }
        r.copy(def + 24, group, 24);
        r.set_u16(group + 24, r.u16(def + 22));
        r.set_u8(group + 26, r.u8(def + 21));
        true
    }
}
