//! The browser can read two small windows of each pinned recording.
//! A plausible final tick is only a hint until the player selects that entry.
use super::{LINE, MAX_FILE, Recording, v1};
use crate::profile::progress;
use alloc::{collections::TryReserveError, vec::Vec};
use core::ffi::CStr;

/// The directory index is part of every replay snapshot. New recordings
/// and named copies always go to the first folder.
pub const CURRENT: &CStr = c"OpenFCEngine-replays";
pub const FOLDERS: [&CStr; 2] = [CURRENT, c"OpenFC-replays"];

#[cfg(windows)]
type Wide = u16;
#[cfg(not(windows))]
type Wide = i32;

pub const MAX_ENTRIES: usize = 512;
pub const READY: u32 = 0;
pub const INCOMPLETE: u32 = 1;
pub const DAMAGED: u32 = 2;
pub const LOAD_FAILED: u32 = 3;

/// Native directory metadata. A scan can discover the file ID, but a
/// later open must verify every identity field against the selected file.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct ReplayFile {
    pub file: [Wide; 256],
    pub date: [u8; 20],
    pub size: u64,
    pub modified: u64,
    pub file_id: u64,
    pub directory_id: u64,
    pub volume: u32,
    pub legacy: u32,
}

impl ReplayFile {
    pub fn folder(&self) -> Option<&'static CStr> {
        FOLDERS.get(self.legacy as usize).copied()
    }

    /// A named copy can survive a failure to reopen it. The next scan
    /// needs just these two fields to focus the published file.
    pub fn identity(volume: u32, file_id: u64) -> Self {
        Self {
            file: [0; 256],
            date: [0; 20],
            size: 0,
            modified: 0,
            file_id,
            directory_id: 0,
            volume,
            legacy: 0,
        }
    }

    fn saved(&self) -> bool {
        self.legacy == 0
            && self.file.iter().zip(b"saved-").all(|(&wide, expected)| {
                u8::try_from(wide).is_ok_and(|byte| byte.eq_ignore_ascii_case(expected))
            })
    }

    pub(super) fn name(&self) -> &[Wide] {
        let end = self
            .file
            .iter()
            .position(|&w| w == 0)
            .unwrap_or(self.file.len());
        &self.file[..end]
    }

    fn precedes(&self, other: &Self) -> bool {
        other
            .modified
            .cmp(&self.modified)
            .then(self.legacy.cmp(&other.legacy))
            .then_with(|| self.name().cmp(other.name()))
            .is_lt()
    }
}

/// The browser passes one pointer-free selection to its viewer child.
/// Only the native snapshot crosses the file service boundary.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Entry {
    pub source: ReplayFile,
    pub archive: [u8; 16],
    pub sha: [u8; 65],
    pub saved: u32,
    pub status: u32,
    pub mode: u32,
    pub slot: u32,
    pub players: u32,
    pub level: u32,
    pub custom: u32,
    pub assisted: u32,
    pub ticks: u32,
}

impl From<ReplayFile> for Entry {
    fn from(source: ReplayFile) -> Self {
        Self {
            saved: source.saved().into(),
            source,
            archive: [0; 16],
            sha: [0; 65],
            status: READY,
            mode: 0,
            slot: 0,
            players: 0,
            level: 0,
            custom: 0,
            assisted: 0,
            ticks: 0,
        }
    }
}

impl Entry {
    pub fn identify(&mut self, r: &Recording) {
        self.archive = r.archive;
        self.sha = r.sha;
        let selection = progress::selection(&r.progress);
        self.mode = selection.mode;
        self.slot = selection.slot;
        self.players = selection.players;
        self.level = selection.level;
        self.custom = u32::from(r.custom);
        self.assisted = u32::from(r.assisted);
    }
}

/// Keep only the newest files. Reserve the full bounded capacity before
/// the first scan so the browser can report allocation failure and reuse
/// the same storage on every refresh.
pub struct Catalog {
    entries: Vec<Entry>,
    pub oversized: u32,
    pub omitted: u32,
    pub errors: u32,
}

impl Catalog {
    pub fn try_new() -> Result<Self, TryReserveError> {
        let mut entries = Vec::new();
        entries.try_reserve_exact(MAX_ENTRIES)?;
        Ok(Self {
            entries,
            oversized: 0,
            omitted: 0,
            errors: 0,
        })
    }

    pub fn entries(&self) -> &[Entry] {
        &self.entries
    }

    pub fn clear(&mut self) {
        self.entries.clear();
        self.oversized = 0;
        self.omitted = 0;
        self.errors = 0;
    }

    pub fn insert(&mut self, entry: Entry) {
        if entry.source.folder().is_none() {
            return;
        }
        // A file too large to reopen must not displace a usable recording.
        // Empty files stay in the list for confirmed manual deletion.
        if entry.source.size > MAX_FILE as u64 {
            self.oversized = self.oversized.saturating_add(1);
            return;
        }
        let target = self
            .entries
            .partition_point(|old| !entry.source.precedes(&old.source));
        if self.entries.len() == MAX_ENTRIES {
            self.omitted = self.omitted.saturating_add(1);
            if target == MAX_ENTRIES {
                return;
            }
            self.entries.pop();
        }
        self.entries.insert(target, entry);
    }

    /// Probe only the retained rows. Unreadable files leave an error
    /// count and a damaged but readable recording stays selectable.
    pub fn inspect(&mut self, probe: impl FnMut(&mut Entry) -> bool) {
        let before = self.entries.len();
        self.entries.retain_mut(probe);
        self.errors += (before - self.entries.len()) as u32;
    }
}

pub fn tail(bytes: &[u8], size: u64) -> Result<u32, u32> {
    if bytes.is_empty() || bytes.len() > LINE {
        return Err(DAMAGED);
    }
    let end = bytes.strip_suffix(b"\n").ok_or(INCOMPLETE)?;
    let start = end.iter().rposition(|&b| b == b'\n').ok_or(INCOMPLETE)? + 1;
    let line = &end[start..];
    if line.get(9) != Some(&b'Z') {
        return Err(INCOMPLETE);
    }
    let (row, footer) = v1::decode(line).ok_or(DAMAGED)?;
    if !(1..=999_999_999).contains(&row) {
        return Err(DAMAGED);
    }
    // A loader can reject a map after its seed and load batches were
    // recorded. This footer explains the attempt, but cannot end playback.
    if footer.fields == "tick=0 reason=load-failed" {
        return Err(LOAD_FAILED);
    }
    let (ticks, _, _) = v1::ending(footer.fields).ok_or(DAMAGED)?;
    if u64::from(ticks) > size / 16 || row <= ticks {
        return Err(DAMAGED);
    }
    Ok(ticks)
}
