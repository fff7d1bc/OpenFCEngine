//! A lobby has its own catalogue. Only an agreed round may take the
//! active map binding from setup. Filenames never travel over the link.
use super::{ARCHIVE, Digest, File, MAX_NAME, Menu, menu};
use crate::maps::chooser::Directory;
use alloc::{collections::BTreeSet, vec::Vec};

#[derive(Clone, Debug)]
pub(crate) struct LanMap {
    pub digest: Digest,
    pub label: [u8; MAX_NAME],
}

pub(crate) fn lan_maps() -> Vec<LanMap> {
    let mut catalogue = Menu::new();
    catalogue.scan();
    let mut choices = Vec::new();
    let mut seen = BTreeSet::new();
    if let Some(dir) = catalogue.directory {
        for row in catalogue.rows {
            if let Some(digest) = dir.open(row.source).and_then(|mut file| file.digest())
                && seen.insert(digest.0)
            {
                choices.push(LanMap {
                    digest,
                    label: row.label,
                });
            }
        }
    }
    choices
}

/// Local Custom PA and a network round may use completely different
/// files. Keep the local rows, selected name and open handle together.
#[must_use]
pub(crate) struct LocalPicker(Menu);

impl LocalPicker {
    pub(crate) fn restore(self) {
        menu(|m| *m = self.0);
    }
}

pub(crate) fn lan_prepare(digest: Option<Digest>) -> Option<LocalPicker> {
    let mut round = Menu::new();
    // Recheck the file on the handle kept for all rematches. Even a
    // missing file after Ready must leave the local selection untouched.
    if let Some(key) = digest
        && !round.replay(ARCHIVE, key, true, 0)
    {
        return None;
    }
    Some(LocalPicker(menu(|m| core::mem::replace(m, round))))
}
