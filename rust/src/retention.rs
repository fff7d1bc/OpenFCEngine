//! Automatic removal applies only to matches enrolled by a live writer.
//! A directory scan never confers ownership. A setting change forgets the
//! entire queue, leaving every previously recorded file in place.
#![forbid(unsafe_code)]
use crate::{
    profile::progress::{AIRPORT, MISSION, MODE, PA},
    replay::{
        MAX_FILE, Recording,
        catalogue::{CURRENT, Entry, READY, ReplayFile},
    },
    stock,
};

const CAPACITY: usize = 100;
const MAGIC: [u8; 8] = *b"FCRKEEP1";
pub(crate) const UNKNOWN: u32 = u32::MAX;

pub(crate) fn supported(limit: u32) -> bool {
    matches!(limit, 0 | 50 | 100)
}

/// The writer has a narrower grammar than the browser. The last two
/// decimal fields have variable width. No alternate streams, directory
/// separators, signed fields or case-insensitive matches qualify.
fn generated(name: &[u8]) -> bool {
    let Some(stem) = name
        .strip_prefix(b"match-")
        .and_then(|n| n.strip_suffix(b".fcr"))
    else {
        return false;
    };
    let mut fields = stem.split(|&v| v == b'-');
    for width in [8, 6, 3, 10, 10] {
        let Some(field) = fields.next() else {
            return false;
        };
        if field.is_empty()
            || field.len() > width
            || (width != 10 && field.len() != width)
            || !field.iter().all(u8::is_ascii_digit)
        {
            return false;
        }
    }
    fields.next().is_none()
}
fn generated_wide<T: Copy + Into<i32>>(name: &[T]) -> bool {
    let mut bytes = [0; 64];
    for (i, &unit) in name.iter().take(64).enumerate() {
        let Ok(value) = u8::try_from(unit.into()) else {
            return false;
        };
        if value == 0 {
            return generated(&bytes[..i]);
        }
        bytes[i] = value;
    }
    false
}

pub(crate) fn from_writer(entry: &ReplayFile) -> bool {
    entry.legacy == 0 && generated_wide(&entry.file)
}
pub(crate) fn trackable(entry: &Entry) -> bool {
    entry.source.legacy == 0 && entry.saved == 0 && entry.status == READY
}

/// A marked recording, custom map or campaign continuation can be part
/// of a chain that cannot be replayed independently. Protect it.
pub(crate) fn eligible(record: &Recording) -> bool {
    if record.complete == 0 || record.custom != 0 {
        return false;
    }
    let campaign = record.progress[MODE] != 0;
    let slot = record.progress[if campaign { MISSION } else { PA }];
    if campaign && slot == AIRPORT {
        return false;
    }
    let Some(archive) = stock::archive(campaign, slot, false) else {
        return false;
    };
    if !record.archive.starts_with(archive.to_bytes_with_nul()) {
        return false;
    }
    record.sha[64] == 0 && stock::matches(archive.to_bytes(), &record.sha[..64])
}

// This is the existing little-endian Windows ledger. The last seven
// bytes of each slot used to be implicit padding. They are part of the
// checksum and must survive the movement of an existing entry.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(C)]
pub(crate) struct Owned {
    pub id: u64,
    pub bytes: u64,
    pub modified: u64,
    pub file: [u16; 64],
    pub digest: [u8; 65],
    reserved: [u8; 7],
}
impl Owned {
    const EMPTY: Self = Self {
        id: 0,
        bytes: 0,
        modified: 0,
        file: [0; 64],
        digest: [0; 65],
        reserved: [0; 7],
    };

    pub(crate) fn candidate(path: &[u8], bytes: u32) -> Option<Self> {
        let name = path.strip_prefix(CURRENT.to_bytes())?.strip_prefix(b"/")?;
        if bytes == 0 || bytes as usize > MAX_FILE || !generated(name) {
            return None;
        }
        let mut item = Self {
            bytes: bytes.into(),
            ..Self::EMPTY
        };
        for (out, &c) in item.file.iter_mut().zip(name) {
            *out = c.into();
        }
        Some(item)
    }

    fn same_name<T: Copy + Into<i32>>(&self, other: &[T]) -> bool {
        for (&a, &b) in self.file.iter().zip(other) {
            if i32::from(a) != b.into() {
                return false;
            }
            if a == 0 {
                return true;
            }
        }
        true
    }
    fn matches(&self, e: &ReplayFile) -> bool {
        self.id == e.file_id
            && self.bytes == e.size
            && self.modified == e.modified
            && self.same_name(&e.file)
    }
}

#[repr(C)]
pub(crate) struct Ledger {
    magic: [u8; 8],
    directory: u64,
    id: u64,
    pub ticket: u64,
    pub volume: u32,
    pub limit: u32,
    count: u32,
    pub checksum: u32,
    queue: [Owned; CAPACITY],
}
const _: () = {
    assert!(size_of::<Owned>() == 224);
    assert!(size_of::<Ledger>() == 48 + CAPACITY * 224);
    assert!(core::mem::offset_of!(Ledger, checksum) == 44);
};

impl Ledger {
    /// Called only on newly created, zero-initialized storage.
    pub(crate) fn initialize(&mut self, directory: u64, volume: u32, id: u64) {
        self.magic = MAGIC;
        self.directory = directory;
        self.volume = volume;
        self.id = id;
    }

    pub(crate) fn valid(&self, directory: u64, volume: u32, id: u64) -> bool {
        self.magic == MAGIC
            && self.directory == directory
            && self.volume == volume
            && self.id == id
            && supported(self.limit)
            && self.count <= self.limit
            && (self.limit == 0) == (self.ticket == 0)
    }

    pub(crate) fn reset(&mut self, limit: u32, ticket: u64) {
        self.ticket = ticket;
        self.limit = limit;
        self.count = 0;
        self.queue.fill(Owned::EMPTY);
    }

    fn items(&self) -> &[Owned] {
        &self.queue[..self.count as usize]
    }

    pub(crate) fn index(&self, entry: &ReplayFile) -> Option<usize> {
        if self.directory != entry.directory_id || self.volume != entry.volume {
            return None;
        }
        self.items().iter().position(|m| m.matches(entry))
    }

    pub(crate) fn digest(&self, index: usize) -> &[u8; 65] {
        &self.items()[index].digest
    }

    pub(crate) fn forget(&mut self, index: usize) {
        let count = self.count as usize;
        self.queue.copy_within(index + 1..count, index);
        self.count -= 1;
        self.queue[count - 1] = Owned::EMPTY;
    }

    /// The caller can retire the oldest recording only after the new
    /// queue is durable. A changed or busy recording never gets a retry.
    pub(crate) fn enroll(
        &mut self,
        item: Owned,
        store: impl FnOnce(&mut Self) -> bool,
    ) -> Option<(ReplayFile, [u8; 65])> {
        if self.limit == 0
            || self
                .items()
                .iter()
                .any(|m| m.id == item.id || m.same_name(&item.file))
        {
            return None;
        }
        let oldest = if self.count == self.limit {
            let oldest = self.queue[0];
            self.forget(0);
            Some(oldest)
        } else {
            None
        };
        self.queue[self.count as usize] = item;
        self.count += 1;
        if !store(self) {
            return None;
        }
        // Reconstruct a snapshot only for a generated match. The native
        // removal still rechecks the long name, identity and digest.
        let retired = oldest.filter(|m| m.bytes != 0 && generated_wide(&m.file))?;
        let mut entry = ReplayFile::identity(self.volume, retired.id);
        entry.directory_id = self.directory;
        entry.size = retired.bytes;
        entry.modified = retired.modified;
        for (out, &code) in entry.file.iter_mut().zip(&retired.file) {
            *out = code as _;
        }
        Some((entry, retired.digest))
    }
}
#[cfg(test)]
mod tests;
