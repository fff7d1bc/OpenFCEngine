//! Both banks belong to a mission. Release messages can still see every
//! live bucket, while pending owners are released after those heads clear.
use super::{
    ACTIVE, AGGREGATE_QUEUE, DEFINITIONS, METHOD, MODES, NEWEST, PROXIMITY, Storage, World,
    actors::{AGGREGATE_POOL, PUBLISHING},
    bolt, buckets,
    catalogue::AGGREGATES,
};
use crate::{pool::Route, sprites::owner::ACTIVE as SPRITE_OWNERS};

const PAGE: u32 = 256;
const SLOTS: u32 = 2 * PAGE;
const HEAD_BYTES: usize = (AGGREGATE_QUEUE - ACTIVE) as usize;

pub trait Mission: Storage {
    fn begin_area(&self);
    fn end_area(&self);
    fn aggregates(&self, count: u32) -> u32;
    fn release_owner(&self, handler: u32, owner: u32);
}

impl<H: Mission> World<'_, H> {
    pub fn begin(&self) {
        let r = self.r;
        r.clear(AGGREGATES, (4 * PAGE) as usize);
        r.clear(DEFINITIONS, (4 * SLOTS) as usize);
        // Only the status byte of each mode record resets on re-entry.
        for i in 0..SLOTS {
            r.set_u8(MODES + 4 * i, 0);
        }
        r.set_u8(PUBLISHING, 0);
        bolt::POOL.create(r, 72, 10, |bytes| self.host.allocate(bytes, Route::High));
        self.host.begin_area();
        r.set_u32(AGGREGATE_POOL, self.host.aggregates(PAGE));
        r.set_u32(AGGREGATE_QUEUE, 0);
        r.clear(ACTIVE, HEAD_BYTES);
        r.set_u32(NEWEST, 0);
        r.set_u32(SPRITE_OWNERS, 0);
    }

    fn release_owners(&self, mut owner: u32) {
        while owner != 0 {
            let next = self.r.u32(owner);
            self.host.release_owner(self.r.u32(owner + METHOD), owner);
            owner = next;
        }
    }

    fn release_table(&self, table: u32, count: u32) {
        for i in 0..count {
            let slot = table + 4 * i;
            let record = self.r.u32(slot);
            if record != 0 {
                self.host.free(record);
            }
            self.r.set_u32(slot, 0);
        }
    }

    pub fn end(&self) {
        let r = self.r;
        for slot in buckets() {
            self.release_owners(r.u32(slot));
        }
        r.clear(ACTIVE, HEAD_BYTES);
        self.release_owners(r.u32(NEWEST));
        r.set_u32(NEWEST, 0);
        self.release_table(DEFINITIONS, SLOTS);
        self.release_table(AGGREGATES, PAGE);
        let mut item = r.u32(PROXIMITY);
        while item != 0 {
            let data = r.u32(item + 24);
            let next = r.u32(item);
            if data != 0 {
                self.host.free(data);
            }
            self.host.free(item);
            item = next;
        }
        r.set_u32(PROXIMITY, 0);
        self.clear_links();
        bolt::POOL.release(r, |block| self.host.free(block));
        self.host.end_area();
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{
        geometry::Vec3,
        records::{Records, fixture},
    };
    use std::cell::RefCell;

    const FIRST: u32 = 0x490000;
    const SECOND: u32 = FIRST + 256;
    const PENDING: u32 = SECOND + 256;
    const BLOCK: u32 = PENDING + 256;
    struct Probe<'a>(Records<'a>, RefCell<Vec<u32>>);

    impl Storage for Probe<'_> {
        fn allocate(&self, bytes: u32, route: Route) -> u32 {
            assert_eq!((bytes, route), (720, Route::High));
            BLOCK
        }
        fn free(&self, key: u32) {
            self.1.borrow_mut().push(key);
        }
        fn floor(&self, _: Vec3) -> i32 {
            panic!()
        }
    }

    impl Mission for Probe<'_> {
        fn begin_area(&self) {
            assert_eq!(self.0.u32(bolt::POOL.0), BLOCK);
            self.1.borrow_mut().push(1);
        }
        fn end_area(&self) {
            assert_eq!(self.0.u32(bolt::POOL.0), 0);
            self.1.borrow_mut().push(3);
        }
        fn aggregates(&self, count: u32) -> u32 {
            assert_eq!(count, 256);
            self.1.borrow_mut().push(2);
            500
        }
        fn release_owner(&self, handler: u32, owner: u32) {
            let r = self.0;
            assert_eq!(handler, 5);
            assert_eq!(r.u32(NEWEST), PENDING);
            assert_eq!(r.u32(ACTIVE), if owner == PENDING { 0 } else { FIRST });
            r.set_u32(owner, 0);
            self.1.borrow_mut().push(owner);
        }
    }

    #[test]
    fn release_follows_saved_links_and_keeps_each_phase_visible() {
        fixture(0x490000, 0x90000, |r| {
            let world = World {
                r,
                host: Probe(r, RefCell::default()),
            };
            r.set_u32(MODES + 4 * (SLOTS - 1), 0x87654321);
            world.begin();
            assert_eq!(r.u32(MODES + 4 * (SLOTS - 1)), 0x87654300);
            assert_eq!(r.u32(AGGREGATE_POOL), 500);
            r.set_u32(ACTIVE, FIRST);
            r.set_u32(FIRST, SECOND);
            r.set_u32(NEWEST, PENDING);
            for owner in [FIRST, SECOND, PENDING] {
                r.set_u32(owner + METHOD, 5);
            }
            r.set_u32(DEFINITIONS + 4 * (SLOTS - 1), 101);
            r.set_u32(AGGREGATES, 102);
            r.set_u32(PROXIMITY, FIRST);
            r.set_u32(FIRST + 24, 103);
            world.end();
            assert_eq!(
                *world.host.1.borrow(),
                [1, 2, FIRST, SECOND, PENDING, 101, 102, 103, FIRST, BLOCK, 3]
            );
            assert_eq!(r.u32(NEWEST), 0);
            assert_eq!(r.u32(PROXIMITY), 0);
        });
    }
}
