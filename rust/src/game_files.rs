//! Translate PC install paths without ever handing a drive or parent
//! component to the host. Directory spelling remains the host's decision.
#![forbid(unsafe_code)]
use crate::stock;
use core::ffi::CStr;

pub const CAPACITY: usize = 1024;
pub struct Path([u8; CAPACITY]);

fn separator(c: &u8) -> bool {
    matches!(*c, b'/' | b'\\')
}

impl Path {
    pub fn new(requested: &CStr) -> Option<Self> {
        let mut bytes = requested.to_bytes();
        if bytes.first().is_some_and(separator) || bytes.last().is_some_and(separator) {
            return None;
        }
        if let [b'c' | b'C', b':', b'/' | b'\\', rest @ ..] = bytes {
            bytes = rest;
        }
        let mut result = Self([0; CAPACITY]);
        let mut end = 0;
        for part in bytes.split(separator) {
            // Joining a saved root and a filename can double the separator.
            if part.is_empty() || part == b"." {
                continue;
            }
            // The PC buffer reserves both a separator and a terminator
            // even for the first component.
            if part == b".." || part.contains(&b':') || end + part.len() + 2 > CAPACITY {
                return None;
            }
            if end != 0 {
                result.0[end] = b'/';
                end += 1;
            }
            result.0[end..end + part.len()].copy_from_slice(part);
            end += part.len();
        }
        (end != 0).then_some(result)
    }

    pub fn name(&self) -> &CStr {
        CStr::from_bytes_until_nul(&self.0).unwrap()
    }

    /// A known archive under any directory starts a visit. Only the
    /// Missions directory may redirect an open to the pinned custom map.
    pub fn archive(&self) -> Option<(&'static CStr, bool)> {
        let mut parts = self.name().to_bytes().rsplit(|&c| c == b'/');
        let name = parts.next()?;
        let directory = parts.next()?;
        Some((
            stock::canonical(name)?,
            directory.eq_ignore_ascii_case(b"missions"),
        ))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::ffi::CString;

    #[test]
    fn install_media_and_unknown_directories() {
        let path = Path::new(c"c:\\\\MiSSIONS/./mp").unwrap();
        assert_eq!(path.name(), c"MiSSIONS/mp");
        assert_eq!(path.archive(), Some((c"Mp", true)));
        let path = Path::new(c".\\FCopLAPD\\MISSIONS\\hK").unwrap();
        assert_eq!(path.name(), c"FCopLAPD/MISSIONS/hK");
        assert_eq!(path.archive(), Some((c"Hk", true)));
        let path = Path::new(c"NoMissions/Mp").unwrap();
        assert_eq!(path.archive(), Some((c"Mp", false)));
        assert_eq!(Path::new(c"Mp").unwrap().archive(), None);
        assert_eq!(Path::new(c"missions/GlblData").unwrap().archive(), None);
    }

    #[test]
    fn rejects_roots_traversal_and_full_buffers() {
        for name in [
            c"",
            c".",
            c"/Missions/Mp",
            c"\\server",
            c"D:/Mp",
            c"C:Mp",
            c"a:stream",
            c"./../Mp",
            c"a/\\",
            c"C:\\",
        ] {
            assert!(Path::new(name).is_none());
        }
        let limit = CString::new(vec![b'x'; CAPACITY - 2]).unwrap();
        assert!(Path::new(&limit).is_some());
        let long = CString::new(vec![b'x'; CAPACITY - 1]).unwrap();
        assert!(Path::new(&long).is_none());
        let name = CString::new("x/".repeat(CAPACITY / 2 - 1) + "y").unwrap();
        assert_eq!(Path::new(&name).unwrap().name(), name.as_c_str());
    }
}
