//! One catalogue for the setup screen and replay resolution. A player
//! selects a particular file version. A recording selects by content even
//! after a rename. In both cases the held file survives automatic retries.
#![forbid(unsafe_code)]
use super::inspect::Result;
use alloc::vec::Vec;
use core::ffi::CStr;

pub(crate) const NO_FILES: &CStr = c"NO CUSTOM MISSIONS YET.";
pub(crate) const ALLOCATION: &CStr = c"CANNOT ALLOCATE MAP LIST.";
const CHANGED: &CStr = c"FILE CHANGED OR UNREADABLE.";
const UNREADABLE: &CStr = c"CANNOT READ MAP FILE.";
pub const SLOT: usize = 4;
pub const ARCHIVE: &CStr = c"Mp";
pub const MAX_NAME: usize = 260;
#[cfg(windows)]
pub type Unit = u16;
#[cfg(not(windows))]
pub type Unit = u32;
pub type Name = [Unit; MAX_NAME];

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct Digest(pub [u8; 65]);
impl Digest {
    pub fn from_c_str(s: &CStr) -> Option<Self> {
        Some(Self(s.to_bytes_with_nul().try_into().ok()?))
    }
    fn text(&self) -> &str {
        str::from_utf8(&self.0[..64]).unwrap_or("?")
    }
}

pub trait File {
    fn validate(&mut self) -> Result;
    fn digest(&mut self) -> Option<Digest>;
    fn rewind(&mut self) -> bool;
}

/// The native walker sees regular files before structural validation.
/// Bound the whole catalogue, including duplicates and unreadable maps.
pub(crate) fn reserve_entry<T>(entries: &mut Vec<T>) -> Result {
    if entries.len() >= 32_768 {
        return Err(c"TOO MANY FILES IN FOLDER.");
    }
    entries.try_reserve(1).map_err(|_| ALLOCATION)
}

pub struct Info {
    pub name: Name,
    pub size: u64,
    pub preferred: bool,
}

pub trait Directory: Sized {
    type Handle: File;
    fn scan() -> Result<Self>;
    fn count(&self) -> usize;
    /// Scan returns names sorted by the same native comparison.
    fn equal(&self, left: usize, right: usize) -> bool;
    fn info(&self, source: usize, preferred: &Name) -> Info;
    fn open(&self, source: usize) -> Option<Self::Handle>;
    fn refresh(&mut self) -> Result;
    fn stock_identity() -> Option<Digest>;
}

// Every load from the picker checks the same snapshot until Refresh,
// even after visiting a different row or a failed read.
#[derive(Clone, Copy)]
enum Snapshot {
    Unseen,
    Unreadable,
    Selected(Digest),
}

pub struct Row {
    pub source: usize,
    pub name: Name,
    pub label: [u8; MAX_NAME],
    size: u32,
    snapshot: Snapshot,
}

fn label(name: &Name) -> [u8; MAX_NAME] {
    let mut out = [0; MAX_NAME];
    let mut next = 0;
    let mut high = false;
    for &unit in name.iter().take(MAX_NAME - 1).take_while(|&&u| u != 0) {
        let c = unit as usize;
        if !(high && (0xdc00..=0xdfff).contains(&c)) {
            out[next] = if (32..127).contains(&c) {
                (c as u8).to_ascii_uppercase()
            } else {
                b'?'
            };
            next += 1;
        }
        high = (0xd800..=0xdbff).contains(&c);
    }
    out
}

pub struct Bound<H> {
    pub index: usize,
    pub file: H,
    pub digest: Digest,
}

pub struct Picker<D: Directory> {
    pub active: bool,
    pub rows: Vec<Row>,
    pub directory: Option<D>,
    preferred: Name,
    pub choice: Option<usize>,
    pub status: Option<&'static CStr>,
    pub bound: Option<Bound<D::Handle>>,
}

impl<D: Directory> Picker<D> {
    pub const fn new() -> Self {
        Self {
            active: false,
            directory: None,
            preferred: [0; MAX_NAME],
            rows: Vec::new(),
            choice: None,
            status: None,
            bound: None,
        }
    }

    pub fn leave(&mut self) {
        *self = Self {
            preferred: self.preferred,
            ..Self::new()
        };
    }

    pub fn select(&mut self, index: usize) {
        if self.bound.as_ref().is_some_and(|b| b.index != index) {
            return;
        }
        let (Some(row), Some(dir)) = (self.rows.get_mut(index), self.directory.as_ref()) else {
            return;
        };
        self.choice = Some(index);
        self.preferred = row.name;
        if self.active && self.bound.is_none() && matches!(row.snapshot, Snapshot::Unseen) {
            row.snapshot = dir
                .open(row.source)
                .and_then(|mut f| f.digest())
                .map_or(Snapshot::Unreadable, Snapshot::Selected);
        }
        crate::log!("custom selection={} count={}", index + 1, self.rows.len());
    }

    fn collect(&mut self) -> Result {
        let dir = D::scan()?;
        let count = dir.count();
        if count == 0 {
            return Err(NO_FILES);
        }
        self.rows.try_reserve_exact(count).map_err(|_| ALLOCATION)?;
        let mut reason = None;
        let mut source = 0;
        while source < count {
            let item = dir.info(source, &self.preferred);
            let mut next = source + 1;
            while next < count && dir.equal(source, next) {
                next += 1;
            }
            let copies = next - source;
            let check = if copies != 1 {
                Err(c"DUPLICATE MAP NAMES.")
            } else {
                dir.open(source)
                    .ok_or(c"CANNOT OPEN MAP FILE.")
                    .and_then(|mut f| f.validate())
            };
            match check {
                Ok(()) => {
                    if item.preferred {
                        self.choice = Some(self.rows.len())
                    }
                    self.rows.push(Row {
                        source,
                        name: item.name,
                        label: label(&item.name),
                        size: item.size as u32,
                        snapshot: Snapshot::Unseen,
                    });
                }
                Err(why) => {
                    if reason.is_none() || reason == Some(c"EXPECTED A COMPILED PC MISSION.") {
                        reason = Some(why);
                    }
                    crate::log!(
                        "custom skipped={} reason={}",
                        copies,
                        why.to_str().unwrap_or("?")
                    );
                }
            }
            source = next;
        }
        self.directory = Some(dir);
        if self.rows.is_empty() {
            return Err(reason.unwrap_or(NO_FILES));
        }
        if reason.is_some() {
            return Err(c"SOME FILES SKIPPED.");
        }
        Ok(())
    }

    pub fn scan(&mut self) {
        if self.bound.is_some() {
            return;
        }
        self.directory = None;
        self.rows.clear();
        self.choice = None;
        self.status = self.collect().err();
        crate::log!(
            "custom catalogue maps={} status={}",
            self.rows.len(),
            self.status.and_then(|s| s.to_str().ok()).unwrap_or("ok")
        );
        if !self.rows.is_empty() {
            self.select(self.choice.unwrap_or(0))
        }
    }

    fn bind(&mut self, index: usize, expected: Digest, recorded: bool) -> Result {
        let mut file = self
            .directory
            .as_ref()
            .and_then(|d| d.open(self.rows[index].source))
            .ok_or(CHANGED)?;
        // Show structural errors for the player's selection. Searching a
        // recording can touch many files, so only parse its match again.
        if !recorded {
            file.validate()?
        }
        let digest = file.digest().ok_or(UNREADABLE)?;
        if digest != expected {
            return Err(CHANGED);
        }
        if recorded {
            if !file.rewind() {
                return Err(UNREADABLE);
            }
            file.validate()?;
        }
        self.bound = Some(Bound {
            index,
            file,
            digest,
        });
        crate::log!(
            "custom bound slot={} selection={} sha256={}",
            SLOT,
            index + 1,
            digest.text()
        );
        Ok(())
    }

    pub fn prepare(&mut self) -> Result {
        if self.bound.is_some() {
            return Ok(());
        }
        let index = self.choice.ok_or(c"SELECT A VALID PC PA MAP.")?;
        let Snapshot::Selected(expected) = self.rows[index].snapshot else {
            return Err(CHANGED);
        };
        self.directory.as_mut().ok_or(CHANGED)?.refresh()?;
        self.bind(index, expected, false)
    }

    // A name lookup for the replay browser must leave setup and any live
    // file untouched. An unopened folder is inspected in a temporary list.
    pub fn find(&self, key: Digest) -> Option<(u32, [u8; MAX_NAME])> {
        if self.directory.is_none() && !self.active && self.bound.is_none() {
            let mut probe = Self::new();
            let _ = probe.collect();
            probe.lookup(key)
        } else {
            self.lookup(key)
        }
    }

    fn lookup(&self, key: Digest) -> Option<(u32, [u8; MAX_NAME])> {
        let dir = self.directory.as_ref()?;
        self.rows
            .iter()
            .find_map(|r| (dir.open(r.source)?.digest() == Some(key)).then_some((r.size, r.label)))
    }

    pub fn replay(&mut self, archive: &CStr, key: Digest, tagged: bool, hint: u32) -> bool {
        if archive != ARCHIVE {
            return !tagged;
        }
        // In-place replacement recordings have no picker tag. Prefer the
        // installed slot when it already holds the right mission.
        if !tagged && D::stock_identity() == Some(key) {
            return true;
        }
        if let Some(b) = &self.bound {
            return b.digest == key && self.active == tagged;
        }
        self.scan();
        // A stale size hint changes search order only. All candidates still
        // have to match the complete digest on the held file.
        for retry in [false, true] {
            for i in 0..self.rows.len() {
                if (hint != 0 && self.rows[i].size != hint) != retry {
                    continue;
                }
                if self.bind(i, key, true).is_ok() {
                    self.select(i);
                    self.active = tagged;
                    crate::log!(
                        "custom replay tagged={} matched={}",
                        u8::from(tagged),
                        key.text()
                    );
                    return true;
                }
            }
            if hint == 0 {
                break;
            }
        }
        crate::log!(
            "replay archive mismatch Mp expected={} in mods/custom_missions",
            key.text()
        );
        false
    }
}

#[cfg(test)]
mod tests;
