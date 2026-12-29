//! Disposable, renderer-owned colour squares. Reopen an existing file
//! only after checking its tag. Allocation sizes come from the selected
//! filter, never the disk index.
use super::scale::{Art, PIXELS, factor};
#[cfg(test)]
mod tests;

const FORMAT: [u8; 16] = *b"OpenFC-HD-art-2\0";
const BLOCKS: usize = 640;
const BLOCK_BYTES: usize = PIXELS * 4 * 2;
pub type Key = [u8; 32];
pub type Identity = [u8; 64];

#[derive(Clone, Copy)]
#[repr(C)]
struct Entry {
    input: Key,
    checksum: [u64; 2],
    blocks: u32,
    reserved: u32,
}
impl Entry {
    const EMPTY: Self = Self {
        input: [0; 32],
        checksum: [0; 2],
        blocks: 0,
        reserved: 0,
    };
}

/// The existing file layout contains only integer fields, with no gaps.
/// All supported desktop targets store these fields little-endian.
#[repr(C)]
pub struct Index {
    format: [u8; 16],
    binary: Identity,
    next: u32,
    reserved: u32,
    entries: [Entry; BLOCKS],
}
const _: () = assert!(size_of::<Entry>() == 56 && size_of::<Index>() == 88 + 56 * BLOCKS);
impl Index {
    const EMPTY: Self = Self {
        format: FORMAT,
        binary: [0; 64],
        next: 0,
        reserved: 0,
        entries: [Entry::EMPTY; BLOCKS],
    };
    fn reserve(&self, blocks: usize) -> usize {
        if self.next as usize <= BLOCKS - blocks {
            self.next as usize
        } else {
            0
        }
    }
    fn publish(&mut self, start: usize, updated: Entry) {
        let end = start + updated.blocks as usize;
        // Clear all overlapping pages before publishing the replacement.
        // A corrupt block count must not overflow the overlap check.
        for (i, entry) in self.entries[..end].iter_mut().enumerate() {
            if entry.blocks as usize > start.saturating_sub(i) {
                entry.blocks = 0;
            }
        }
        self.entries[start] = updated;
        self.next = end as u32;
    }
}

pub enum Opened {
    Created,
    Existing(u64),
}
pub trait Store {
    fn open(&mut self) -> Option<Opened>;
    fn close(&mut self);
    fn tag(&mut self) -> Option<[u8; 16]>;
    fn load(&mut self, index: &mut Index) -> bool;
    fn save(&mut self, index: &Index, truncate: bool) -> bool;
    fn read(&mut self, offset: u32, pixels: &mut [u16]) -> bool;
    fn write(&mut self, offset: u32, pixels: &[u16]) -> bool;
    fn digest(&mut self, binary: &Identity, mode: i32, art: Art<'_>) -> Option<Key>;
}

fn offset(block: usize) -> u32 {
    (size_of::<Index>() + block * BLOCK_BYTES) as u32
}

/// Two independent lanes of pixel words detect incomplete writes and
/// disk corruption. The host supplies the original SHA-256 input key.
fn checksum(key: &Key, pixels: &[u16]) -> [u64; 2] {
    let mut lanes = [0, 8].map(|i| u64::from_le_bytes(key[i..i + 8].try_into().unwrap()));
    for pair in pixels.as_chunks::<2>().0 {
        for j in 0..2 {
            lanes[j] = (lanes[j] ^ u64::from(pair[j])).wrapping_mul(1099511628211);
        }
    }
    lanes
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Stats {
    pub hits: u32,
    pub generated: u32,
    pub stored: u32,
    pub rejected: u32,
    pub unavailable: bool,
}
impl Stats {
    const EMPTY: Self = Self {
        hits: 0,
        generated: 0,
        stored: 0,
        rejected: 0,
        unavailable: false,
    };
}

pub struct Cache {
    binary: Option<Identity>,
    ready: bool,
    index: Index,
    stats: Stats,
}
impl Cache {
    pub const fn new() -> Self {
        Self {
            binary: None,
            ready: false,
            index: Index::EMPTY,
            stats: Stats::EMPTY,
        }
    }
    /// Close the previous session before accepting an optional identity.
    /// No disk access until a 2x or 4x page is actually requested.
    pub fn begin(&mut self, store: &mut impl Store, binary: Option<&[u8]>) -> Stats {
        if self.ready {
            store.close();
        }
        self.ready = false;
        self.binary = binary
            .filter(|s| s.iter().all(|b| matches!(b,b'0'..=b'9'|b'a'..=b'f')))
            .and_then(|s| s.try_into().ok());
        core::mem::replace(&mut self.stats, Stats::EMPTY)
    }

    fn open(&mut self, store: &mut impl Store, binary: Identity) -> bool {
        match store.open() {
            None => return false,
            Some(Opened::Created) => {}
            Some(Opened::Existing(size)) => {
                if store.tag() != Some(FORMAT) {
                    return false;
                }
                if size <= u64::from(offset(BLOCKS))
                    && store.load(&mut self.index)
                    && self.index.binary == binary
                    && self.index.next <= BLOCKS as u32
                {
                    return true;
                }
            }
        }
        self.index = Index::EMPTY;
        self.index.binary = binary;
        store.save(&self.index, true)
    }

    fn disable(&mut self, store: &mut impl Store) {
        store.close();
        self.ready = false;
        self.stats.unavailable = true;
    }

    fn find(
        &mut self,
        store: &mut impl Store,
        key: &Key,
        blocks: usize,
        pixels: &mut [u16],
    ) -> bool {
        for (i, entry) in self.index.entries[..=BLOCKS - blocks]
            .iter_mut()
            .enumerate()
        {
            if entry.reserved != 0 || entry.blocks != blocks as u32 || entry.input != *key {
                continue;
            }
            if store.read(offset(i), pixels) && checksum(key, pixels) == entry.checksum {
                return true;
            }
            entry.blocks = 0;
            self.stats.rejected = self.stats.rejected.wrapping_add(1);
        }
        false
    }

    fn insert(&mut self, store: &mut impl Store, key: Key, blocks: usize, pixels: &[u16]) -> bool {
        let start = self.index.reserve(blocks);
        let entry = Entry {
            input: key,
            checksum: checksum(&key, pixels),
            blocks: blocks as u32,
            reserved: 0,
        };
        if !store.write(offset(start), pixels) {
            return false;
        }
        self.index.publish(start, entry);
        store.save(&self.index, false)
    }

    pub fn enlarge(
        &mut self,
        store: &mut impl Store,
        out: &mut [u16],
        art: Art<'_>,
        mode: i32,
    ) -> bool {
        let scale = factor(mode);
        if scale < 2 {
            return false;
        }
        let blocks = scale * scale / 4;
        let pixels = &mut out[..PIXELS * scale * scale];
        let key = self
            .binary
            .filter(|_| !self.stats.unavailable)
            .and_then(|binary| {
                self.ready = self.ready || self.open(store, binary);
                let key = self
                    .ready
                    .then(|| store.digest(&binary, mode, art))
                    .flatten();
                if key.is_none() {
                    self.disable(store);
                }
                key
            });
        if let Some(key) = key
            && self.find(store, &key, blocks, pixels)
        {
            self.stats.hits = self.stats.hits.wrapping_add(1);
            return true;
        }
        art.enlarge(pixels, mode);
        if self.binary.is_some() {
            self.stats.generated = self.stats.generated.wrapping_add(1);
        }
        if let Some(key) = key {
            if self.insert(store, key, blocks, pixels) {
                self.stats.stored = self.stats.stored.wrapping_add(1);
            } else {
                self.disable(store);
            }
        }
        false
    }
}
