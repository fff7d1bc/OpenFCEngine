//! The browser keeps one snapshot. Moving the cursor or switching filters
//! never touches the filesystem. File identity survives sorting and rescans.
#![forbid(unsafe_code)]
use super::{
    catalogue::{Entry, MAX_ENTRIES, READY},
    v1,
};

#[derive(Default, Debug, Clone, Copy, PartialEq, Eq)]
pub enum Filter {
    #[default]
    All,
    Saved,
    Campaign,
    Assault,
    Custom,
}

impl Filter {
    pub const ALL: [Self; 5] = [
        Self::All,
        Self::Saved,
        Self::Campaign,
        Self::Assault,
        Self::Custom,
    ];

    pub fn advance(self, back: bool) -> Self {
        let n = Self::ALL.len();
        Self::ALL[(self as usize + if back { n - 1 } else { 1 }) % n]
    }

    fn includes(self, e: &Entry) -> bool {
        match self {
            Self::All => true,
            Self::Saved => e.saved != 0,
            _ if e.status != READY => false,
            _ if e.custom != 0 => self == Self::Custom,
            _ if e.mode != 0 => self == Self::Campaign,
            _ => self == Self::Assault,
        }
    }
}

impl Entry {
    pub fn first_part(&self) -> bool {
        self.ready_part(b"Lax1")
    }

    pub fn continuation(&self) -> bool {
        self.ready_part(b"Lax2")
    }

    // The header can name either part even when the mission never started.
    fn ready_part(&self, part: &[u8]) -> bool {
        let name = self.archive.split(|&v| v == 0).next().unwrap_or_default();
        self.status == READY && name.eq_ignore_ascii_case(part)
    }

    pub fn same_file(&self, other: &Entry) -> bool {
        self.source.file_id == other.source.file_id && self.source.volume == other.source.volume
    }

    /// Keep the start and end of an imported filename. Use the same
    /// restricted character set as the note editor for the bitmap face.
    pub fn file_label(&self) -> [u8; 56] {
        let name = self.source.name();
        let n = name.len();
        let mut out = [0; 56];
        for (i, column) in out.iter_mut().take(n.min(55)).enumerate() {
            if n > 55 && (26..29).contains(&i) {
                *column = b'.';
                continue;
            }
            let index = if n > 55 && i >= 29 { n - 55 + i } else { i };
            let ch = u8::try_from(name[index])
                .unwrap_or(b'?')
                .to_ascii_uppercase();
            *column = if v1::note_char(ch) { ch } else { b'?' };
        }
        out
    }
}

pub struct Shelf<const PAGE: usize> {
    pub filter: Filter,
    pub first: usize,
    pub count: usize,
    shown: [u16; MAX_ENTRIES],
}

impl<const PAGE: usize> Shelf<PAGE> {
    pub fn new(entries: &[Entry]) -> Self {
        let mut s = Self {
            filter: Filter::All,
            first: 0,
            count: 0,
            shown: [0; MAX_ENTRIES],
        };
        s.select(entries, Filter::All);
        s
    }
    pub fn select(&mut self, entries: &[Entry], filter: Filter) {
        self.filter = filter;
        self.first = 0;
        self.count = 0;
        for (i, e) in entries.iter().take(MAX_ENTRIES).enumerate() {
            if filter.includes(e) {
                self.shown[self.count] = i as u16;
                self.count += 1;
            }
        }
    }
    pub fn rows(&self) -> usize {
        (self.count - self.first).min(PAGE)
    }
    pub fn pages(&self) -> usize {
        self.count.div_ceil(PAGE)
    }
    pub fn page(&self) -> usize {
        self.first / PAGE + 1
    }
    pub fn turn(&mut self, back: bool) {
        let n = self.pages();
        if n > 1 {
            self.first = (self.first / PAGE + if back { n - 1 } else { 1 }) % n * PAGE;
        }
    }
    pub fn item<'a>(&self, entries: &'a [Entry], row: usize) -> Option<&'a Entry> {
        if row >= self.rows() {
            return None;
        }
        entries.get(usize::from(self.shown[self.first + row]))
    }
    /// Prefer the newly saved copy, or the same selection if still present.
    /// After deletion keep its old position, stepping back at the end.
    pub fn refresh(
        &mut self,
        entries: &[Entry],
        selected: &Entry,
        row: usize,
        saved: bool,
    ) -> usize {
        let fallback = if saved { 0 } else { self.first + row };
        self.select(entries, self.filter);
        let pos = self.shown[..self.count]
            .iter()
            .position(|&i| entries[usize::from(i)].same_file(selected))
            .unwrap_or(fallback)
            .min(self.count.saturating_sub(1));
        self.first = pos / PAGE * PAGE;
        pos - self.first
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::replay::catalogue::{DAMAGED, INCOMPLETE, LOAD_FAILED, ReplayFile};
    fn blank(id: u64) -> Entry {
        Entry {
            players: 1,
            ..ReplayFile::identity(0, id).into()
        }
    }

    #[test]
    fn only_a_current_saved_name_marks_a_copy() {
        let mut e = ReplayFile::identity(48, 22);
        assert_eq!((e.volume, e.file_id, e.size), (48, 22, 0));
        for (out, &v) in e.file.iter_mut().zip(b"SaVeD-mark.fcr") {
            *out = v.into();
        }
        assert_eq!(Entry::from(e).saved, 1);
        e.legacy = 1;
        assert_eq!(Entry::from(e).saved, 0);
        e.legacy = 0;
        e.file[3] = 0x100;
        assert_eq!(Entry::from(e).saved, 0);
    }
    #[test]
    fn filter_and_page_use_only_the_snapshot() {
        let mut list: [Entry; 7] = core::array::from_fn(|i| blank(i as u64));
        list[1].mode = 1;
        list[2].status = INCOMPLETE;
        list[2].saved = 1;
        list[4].custom = 1;
        let mut shelf = Shelf::<6>::new(&list);
        shelf.turn(true);
        assert_eq!((shelf.page(), shelf.pages(), shelf.rows()), (2, 2, 1));
        assert_eq!(shelf.item(&list, 0).unwrap().source.file_id, 6);
        assert!(shelf.item(&list, 1).is_none());
        for (f, n) in Filter::ALL.into_iter().zip([7, 1, 1, 4, 1]) {
            assert_eq!(f.advance(true).advance(false), f);
            shelf.select(&list, f);
            assert_eq!(shelf.count, n);
        }
    }

    #[test]
    fn deletion_on_last_page_does_not_leave_an_invisible_cursor() {
        let list: [Entry; 7] = core::array::from_fn(|i| blank(i as u64));
        let mut s = Shelf::<6>::new(&list);
        s.turn(false);
        assert_eq!(s.refresh(&list[..6], &list[6], 0, false), 5);
        assert_eq!(s.first, 0);
        let mut other_volume = list[6];
        other_volume.source.volume = 3;
        assert_eq!(s.refresh(&list, &other_volume, 0, true), 0);
        assert_eq!(s.refresh(&list, &list[6], 0, true), 0);
        assert_eq!(s.first, 6);
        assert_eq!(s.refresh(&[], &list[6], 0, false), 0);
        assert_eq!(s.rows(), 0);
    }

    #[test]
    fn unavailable_airport_files_neither_need_nor_supply_another_part() {
        let mut entry = blank(1);
        for (archive, links) in [(b"lAX1", (true, false)), (b"laX2", (false, true))] {
            entry.archive[..4].copy_from_slice(archive);
            entry.status = READY;
            assert_eq!((entry.first_part(), entry.continuation()), links);
            for status in [INCOMPLETE, DAMAGED, LOAD_FAILED] {
                entry.status = status;
                assert!(!entry.first_part() && !entry.continuation());
            }
        }
    }

    #[test]
    fn imported_name_keeps_both_ends_and_identifies_the_airport_handover() {
        let mut e = blank(1);
        e.archive[..4].copy_from_slice(b"lAX2");
        assert!(e.continuation());
        e.source.file[..80].fill(b'a'.into());
        e.source.file[1] = 0x432;
        e.source.file[79] = b'x'.into();
        let label = e.file_label();
        assert_eq!(&label[..3], b"A?A");
        assert_eq!(&label[26..29], b"...");
        assert_eq!(&label[53..], b"AX\0");
    }
}
