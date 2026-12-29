//! Offsets in saved replays depend on where each new actor lands. A mission
//! owns three stacks of fixed records and an ordered list of free spans for
//! everything else. The page allocator supplies backing storage and overflow.
use crate::records::Records;
mod spans;
use spans::Holes;

const TABLE_BYTES: u32 = 0x810;
const MISSION_BYTES: u32 = 0x2d0000;
const HEADER: u32 = 20;
const SMALL: usize = 0;
const MEDIUM: usize = 1;
const LARGE: usize = 2;

pub trait Storage {
    /// Returns zero if it cannot map the requested buffer.
    fn reserve(&self, bytes: u32) -> u32;
    fn release(&self, address: u32);
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Route {
    Heap,
    High,
    Low,
    Actor,
}

impl Route {
    pub fn from_code(code: u32) -> Option<Self> {
        match code {
            0 => Some(Self::Heap),
            1 => Some(Self::High),
            2 => Some(Self::Low),
            3 => Some(Self::Actor),
            _ => None,
        }
    }
}

pub struct Arena {
    base: u32,
    capacity: u32,
    free: Holes,
    pools: [u32; 3],
}

impl Arena {
    pub const fn empty() -> Self {
        Self {
            base: 0,
            capacity: 0,
            free: Holes::empty(),
            pools: [0; 3],
        }
    }

    pub fn begin(&mut self, storage: &impl Storage) -> bool {
        if self.base != 0 {
            return false;
        }
        let table = storage.reserve(TABLE_BYTES);
        if table == 0 {
            return false;
        }
        // The small directory is allocated first even on a large host.
        // This keeps the first game resource at its recorded offset.
        let mut size = MISSION_BYTES;
        while size > 0 {
            self.base = storage.reserve(size);
            if self.base != 0 {
                self.capacity = size;
                self.free = Holes::new(table, TABLE_BYTES);
                return true;
            }
            size -= 4096;
        }
        storage.release(table);
        false
    }

    pub fn end(&mut self, storage: &impl Storage) {
        if self.base != 0 {
            storage.release(self.base);
            self.free.release(storage);
            *self = Self::empty();
        }
    }

    pub fn reset(&mut self, r: Records<'_>, storage: &impl Storage) {
        r.clear(self.base, self.capacity as usize);
        self.free.reset(r, self.base, self.capacity);
        // Creation, use and release all have different orders.
        self.pools[LARGE] = self.create(r, storage, 150, 360, Route::Low);
        self.pools[SMALL] = self.create(r, storage, 400, 252, Route::Low);
        self.pools[MEDIUM] = self.create(r, storage, 150, 280, Route::Low);
    }

    pub fn release_pools(&mut self, r: Records<'_>, storage: &impl Storage) {
        for pool in self.pools {
            self.free_record(r, storage, pool);
        }
    }

    pub fn crowded(&self) -> bool {
        self.free.crowded()
    }

    pub fn create(
        &mut self,
        r: Records<'_>,
        storage: &impl Storage,
        count: u32,
        width: u32,
        route: Route,
    ) -> u32 {
        let Some((stride, bytes)) = layout(count, width) else {
            return 0;
        };
        let key = self.allocate(r, storage, bytes, route);
        if key == 0 {
            return 0;
        }
        r.set_u32(key, stride);
        r.set_u32(key + 4, key + bytes);
        r.set_u32(key + 8, count);
        r.set_u32(key + 12, count);
        let mut first = 0;
        for i in 0..count {
            let slot = key + HEADER + i * stride;
            r.set_u32(slot, first);
            first = slot;
        }
        r.set_u32(key + 16, first);
        key
    }

    fn actor(&self, r: Records<'_>, bytes: u32) -> Option<u32> {
        for (index, pool) in self.pools.into_iter().enumerate() {
            if pool == 0 {
                continue;
            }
            // The final pool is a last resort, even for an oversized
            // request. Several actors depend on this allocation order.
            if index != LARGE && bytes > r.u32(pool) {
                continue;
            }
            if r.u32(pool + 12) as i32 > 0 {
                return Some(take(r, pool));
            }
        }
        None
    }

    pub fn allocate(
        &mut self,
        r: Records<'_>,
        storage: &impl Storage,
        bytes: u32,
        route: Route,
    ) -> u32 {
        if bytes == 0 {
            return 0;
        }
        if route == Route::Heap {
            let key = storage.reserve(bytes);
            if key != 0 {
                return key;
            }
        }
        if route == Route::Actor
            && let Some(slot) = self.actor(r, bytes)
        {
            return slot;
        }
        let Some(extent) = bytes.checked_add(7).map(|size| size & !3) else {
            return 0;
        };
        let high = matches!(route, Route::High | Route::Actor);
        if let Some(prefix) = self.free.reserve(r, extent, high) {
            r.set_u32(prefix, extent);
            prefix + 4
        } else {
            storage.reserve(extent - 4)
        }
    }

    pub fn free_record(&mut self, r: Records<'_>, storage: &impl Storage, key: u32) {
        if key == 0 {
            return;
        }
        // Include the pool header in its range. Releasing the three
        // headers at shutdown writes a final link before the next reset.
        for pool in [self.pools[SMALL], self.pools[LARGE], self.pools[MEDIUM]] {
            if pool != 0 && key >= pool && key < r.u32(pool + 4) {
                give_back(r, pool, key);
                return;
            }
        }
        if key.wrapping_sub(self.base) < self.capacity {
            let prefix = key - 4;
            self.free.restore(r, storage, prefix, r.u32(prefix));
        } else {
            storage.release(key);
        }
    }
}

fn layout(count: u32, width: u32) -> Option<(u32, u32)> {
    let stride = width.checked_add(3)? & !3;
    if count != 0 && stride == 0 {
        return None;
    }
    Some((stride, count.checked_mul(stride)?.checked_add(HEADER)?))
}

pub fn take(r: Records<'_>, pool: u32) -> u32 {
    let slot = r.u32(pool + 16);
    if slot != 0 {
        r.set_u32(pool + 16, r.u32(slot));
        r.set_u32(pool + 12, r.u32(pool + 12).wrapping_sub(1));
    }
    slot
}
pub fn give_back(r: Records<'_>, pool: u32, slot: u32) {
    r.set_u32(slot, r.u32(pool + 16));
    r.set_u32(pool + 16, slot);
    r.set_u32(pool + 12, r.u32(pool + 12).wrapping_add(1));
}

#[cfg(test)]
mod tests;
