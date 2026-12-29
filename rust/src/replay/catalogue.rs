//! The browser can read two small windows of each pinned recording.
//! A plausible final tick is only a hint until the player selects that entry.
use super::{LINE, Recording, v1};
use crate::profile::progress;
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

/// A snapshot, never an open file or a live cursor. Reopen by identity
/// before playing, deleting, or publishing an annotated copy.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Entry {
    pub file: [Wide; 256],
    pub date: [u8; 20],
    pub archive: [u8; 16],
    pub sha: [u8; 65],
    pub exe: [u8; 65],
    pub size: u64,
    pub modified: u64,
    pub file_id: u64,
    pub directory_id: u64,
    pub volume: u32,
    pub legacy: u32,
    pub saved: u32,
    pub status: u32,
    pub mode: u32,
    pub slot: u32,
    pub players: u32,
    pub level: u32,
    pub custom: u32,
    pub assisted: u32,
    pub has_carry: u32,
    pub ticks: u32,
}

impl Entry {
    pub fn folder(&self) -> Option<&'static CStr> {
        FOLDERS.get(self.legacy as usize).copied()
    }

    /// A named copy can survive a failure to reopen it. The next scan
    /// needs just these two fields to focus the published file.
    pub fn identity(volume: u32, file_id: u64) -> Self {
        Self {
            file: [0; 256],
            date: [0; 20],
            archive: [0; 16],
            sha: [0; 65],
            exe: [0; 65],
            size: 0,
            modified: 0,
            file_id,
            directory_id: 0,
            volume,
            legacy: 0,
            saved: 0,
            status: 0,
            mode: 0,
            slot: 0,
            players: 0,
            level: 0,
            custom: 0,
            assisted: 0,
            has_carry: 0,
            ticks: 0,
        }
    }

    pub fn label(&mut self) {
        self.saved = u32::from(
            self.legacy == 0
                && self.file.iter().zip(b"saved-").all(|(&wide, expected)| {
                    u8::try_from(wide).is_ok_and(|byte| byte.eq_ignore_ascii_case(expected))
                }),
        );
    }

    pub fn identify(&mut self, r: &Recording) {
        self.archive = r.archive;
        self.sha = r.sha;
        self.exe = r.exe;
        let selection = progress::selection(&r.progress);
        self.mode = selection.mode;
        self.slot = selection.slot;
        self.players = selection.players;
        self.level = selection.level;
        self.custom = u32::from(r.custom);
        self.assisted = u32::from(r.assisted);
        self.has_carry = u32::from(r.has_carry);
    }

    fn precedes(&self, other: &Entry) -> bool {
        fn name(e: &Entry) -> &[Wide] {
            let end = e.file.iter().position(|&w| w == 0).unwrap_or(e.file.len());
            &e.file[..end]
        }
        other
            .modified
            .cmp(&self.modified)
            .then(self.legacy.cmp(&other.legacy))
            .then_with(|| name(self).cmp(name(other)))
            .is_lt()
    }
}

/// Keep the newest entries without allocating in proportion to the
/// directory size. The OS may enumerate files in any order.
pub fn insert(entries: &mut [Entry], used: usize, new: Entry) {
    let target = entries[..used].partition_point(|old| !new.precedes(old));
    let end = (used + 1).min(entries.len());
    if target < end {
        entries.copy_within(target..end - 1, target + 1);
        entries[target] = new;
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
