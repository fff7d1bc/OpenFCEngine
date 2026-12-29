//! Live recordings and annotated copies have distinct names. Only a
//! generated match can ever enter the automatic retention queue.
#![forbid(unsafe_code)]
use core::fmt::{self, Write};

#[derive(Default)]
#[repr(C)]
pub struct Stamp {
    year: u32,
    month: u32,
    day: u32,
    hour: u32,
    minute: u32,
    second: u32,
    millisecond: u32,
    pid: u32,
}
impl fmt::Display for Stamp {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(
            f,
            "{:04}{:02}{:02}-{:02}{:02}{:02}-{:03}-{}",
            self.year,
            self.month,
            self.day,
            self.hour,
            self.minute,
            self.second,
            self.millisecond,
            self.pid
        )
    }
}
impl Stamp {
    pub fn recording(&self, visit: u32, mut out: impl Write) -> fmt::Result {
        write!(out, "match-{self}-{visit}.fcr")
    }

    /// The two names must share the same instant, even after a collision.
    #[cfg(any(test, windows))]
    pub fn copy(
        &self,
        attempt: u32,
        mut name: impl Write,
        mut temporary: impl Write,
    ) -> fmt::Result {
        write!(name, "saved-{self}-{attempt}.fcr")?;
        write!(temporary, "saved-{self}-{attempt}.tmp")
    }
}

#[cfg(any(test, not(windows)))]
pub fn random_copy(id: u64, mut name: impl Write, mut temporary: impl Write) -> fmt::Result {
    write!(name, "saved-{id:016x}.fcr")?;
    write!(temporary, ".saved-{id:016x}.tmp")
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::retention::Owned;
    fn eligible(leaf: &str) -> bool {
        let full = format!("OpenFCEngine-replays/{leaf}");
        Owned::candidate(full.as_bytes(), 1).is_some()
    }

    #[test]
    fn only_a_live_match_can_be_enrolled() {
        let clock = Stamp {
            year: 2026,
            month: 12,
            day: 1,
            hour: 3,
            minute: 9,
            second: 0,
            millisecond: 4,
            pid: u32::MAX,
        };
        let mut name = String::new();
        clock.recording(u32::MAX, &mut name).unwrap();
        assert_eq!(name, "match-20261201-030900-004-4294967295-4294967295.fcr");
        assert!(eligible(&name));
        name.clear();
        let mut temp = String::new();
        clock.copy(63, &mut name, &mut temp).unwrap();
        assert_eq!(name, "saved-20261201-030900-004-4294967295-63.fcr");
        assert_eq!(temp, "saved-20261201-030900-004-4294967295-63.tmp");
        assert!(!eligible(&name) && !eligible(&temp));
        name.clear();
        temp.clear();
        random_copy(0x10ac, &mut name, &mut temp).unwrap();
        assert_eq!(name, "saved-00000000000010ac.fcr");
        assert_eq!(temp, ".saved-00000000000010ac.tmp");
        assert!(!eligible(&name) && !eligible(&temp));
    }
}
