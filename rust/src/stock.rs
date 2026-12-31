//! Identities of PC data files. Recordings compare the exact archive name
//! and digest, while launching a game also allows custom mission content.
use core::ffi::CStr;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Kind {
    Required,
    Shared,
    Archive,
    Loading,
}

pub struct Entry {
    pub kind: Kind,
    pub path: &'static CStr,
    pub sha: &'static CStr,
}

impl Entry {
    const fn new(kind: Kind, path: &'static CStr, sha: &'static CStr) -> Self {
        Self { kind, path, sha }
    }
}

// The menu sound bank has its own check. It is intentionally absent here.
#[rustfmt::skip]
pub static FILES: &[Entry] = &[
    Entry::new(Kind::Required, c"febmp.bin", c"f54f50d6cbd6f36cbf63cb3e893c56ebe2013cc524517b64ed7d725d0d3f6b9d"),
    Entry::new(Kind::Archive, c"missions/Conft", c"f45636e80bb8c5dc5da99dec102e3ad5da1631ba40955825dbdff42ce65bfa5f"),
    Entry::new(Kind::Shared, c"missions/GlblData", c"695b7904a5fee1b7fe77ad9ccbdd156c070a6748291539594131bc959788e435"),
    Entry::new(Kind::Archive, c"missions/Hk", c"0ef0507222c099f837a8dee47a756176fa2e7364cf671adbc407c0a472263b80"),
    Entry::new(Kind::Archive, c"missions/Joke", c"112d1182e8aaa485e27542b5f32cccdf9cb34ed8d7a2058c8a4f33e4536c1594"),
    Entry::new(Kind::Archive, c"missions/Lax1", c"a8db40fd3df9f463ebdb5521c9ea4d789f2b398bfcfb6845b083404258eb69df"),
    Entry::new(Kind::Archive, c"missions/Lax2", c"5c916ecc449893209f4ac96402748f527ab883c782f584f7dda23ca2bd049b6e"),
    Entry::new(Kind::Loading, c"missions/LdConF.BMP", c"3c301c24d4f79ec277220fe35c39549b88475b86c26b0509214f6554a6e0733a"),
    Entry::new(Kind::Loading, c"missions/LdCuc.BMP", c"42ed191bc2ba9bfd1b09a4cf644436b6ca99fe46a9013e21daf187ef6900a096"),
    Entry::new(Kind::Loading, c"missions/LdGrf.BMP", c"0e6b3cf8882b994b6ecd94a59af4d5517f3eb84df8f76fa3a8f2a11c72b2a3b7"),
    Entry::new(Kind::Loading, c"missions/LdHg.BMP", c"2ae463d8365699b37bf5a0beed7134b4b2c707efde11fcca766634fd02843c9e"),
    Entry::new(Kind::Loading, c"missions/LdHk.BMP", c"2c28204142e752b659e427a5f2f6d418e42df94d32fd6eea76949b5b96a43c20"),
    Entry::new(Kind::Loading, c"missions/LdJk.BMP", c"d372333526d2f99a173f34d358e9480f1e2187b27fc67b14f3746f4c6a11ea49"),
    Entry::new(Kind::Loading, c"missions/LdLAX1.BMP", c"7381778b5adc90f26969b6ac0663a580713e87909d47be919e5a359b21900a71"),
    Entry::new(Kind::Loading, c"missions/LdLAX2.BMP", c"f1b68f5aa902c21cb09ac9ea7d3b8f2984e19b05221723ea785b762ab6c830e1"),
    Entry::new(Kind::Loading, c"missions/LdLb.BMP", c"4af33b350f037235ca760d9c807d8b357216d65100af08d9b686ff6c9d30914c"),
    Entry::new(Kind::Loading, c"missions/LdMaw.BMP", c"cb466258258d431e8c298bee6aa304b3d7b53a0cdecbe4b575e0e41d1d9367ab"),
    Entry::new(Kind::Loading, c"missions/LdOV.BMP", c"d3135a527e887444f9b4af39877fdacc2b6ce72ce18f2de7faf014073da9f1d4"),
    Entry::new(Kind::Loading, c"missions/LdOVMP.BMP", c"4853132cf82fe6a24373f6dfedd1b3d297e9b8e70ee985e378833916c2ec3486"),
    Entry::new(Kind::Loading, c"missions/LdSlim.BMP", c"899f2a222e9fcbf510cb3261cae53f72a7d5f26a62a898e793c219d5ab7a751e"),
    Entry::new(Kind::Loading, c"missions/LdUN.BMP", c"f5d4fb878369a4a072eca615c5c538d8b9bb771fd373ea54abae8da155385536"),
    Entry::new(Kind::Shared, c"missions/Legal_E.BMP", c"267a7bbbafe6ed36b29e178c1c7395ff1698e3cfd6fcfd1459dfd67800fc3491"),
    Entry::new(Kind::Loading, c"missions/Load.BMP", c"6a0933fd2fb6334025b773bc82433806385cda86d65f8565abaf7a7d6ce26da2"),
    Entry::new(Kind::Archive, c"missions/M1a1", c"cadad41b35fad92b9fac96935a7f9f28e2b657b115aaf4722da1631363f9bebd"),
    Entry::new(Kind::Archive, c"missions/M2c", c"583a0c68bc7a9bd102dbca3e209271cac416029853802713b6844fdfc23719ad"),
    Entry::new(Kind::Archive, c"missions/M3a", c"9607e74aee51f9549ed0e26691615df9e0cb5d55dd93e75ed48a19dea314df1a"),
    Entry::new(Kind::Archive, c"missions/M3b", c"21ff472ec5cce47336c297eff4ddcc445bbd4d8036b9d6139cf93598261c81b5"),
    Entry::new(Kind::Archive, c"missions/M4a1", c"b8c5f95e6e59328513d297578d184c867632a25af84a8846882d45a95d9fb33c"),
    Entry::new(Kind::Archive, c"missions/Mp", c"a8687ad38f22770161cfdba5513c9d069da6ca35247f0ee2c21e7a4165550b63"),
    Entry::new(Kind::Archive, c"missions/Ov", c"2c0ce3a62b1fbbf17dafcc8f7625cffc4a76793abc9785e14de8cccf0b5348c1"),
    Entry::new(Kind::Archive, c"missions/Ovmp", c"9ec38895bd83ee98ef2ebc15548417d5469dec544bf5b191e18ea2dc8686d3f6"),
    Entry::new(Kind::Archive, c"missions/Slim", c"2c373cc6552aa6adc4a82ea35c36c858f572c45f3d4e8ea1109c07be770d5d6f"),
    Entry::new(Kind::Archive, c"missions/Un", c"4dc632d3d979febb12b40abe63724e53d413c7e99a1445c6fe26667b5da559e8"),
];

/// Save captions deliberately keep the original spelling (ConFt and hk).
/// A live open and a replay header both use the canonical PC filename.
pub fn canonical(name: &[u8]) -> Option<&'static CStr> {
    FILES
        .iter()
        .filter(|entry| entry.kind == Kind::Archive)
        .find_map(|entry| {
            let file = CStr::from_bytes_with_nul(
                entry.path.to_bytes_with_nul().strip_prefix(b"missions/")?,
            )
            .ok()?;
            file.to_bytes().eq_ignore_ascii_case(name).then_some(file)
        })
}

/// The second airport inherits the first visit. It has no separate menu slot.
pub fn archive(campaign: bool, slot: u8, continuation: bool) -> Option<&'static CStr> {
    use crate::profile::progress::{ASSAULT, CAMPAIGN};
    if continuation {
        return Some(c"Lax2");
    }
    let names: &[&str] = if campaign { &CAMPAIGN } else { &ASSAULT };
    canonical(names.get(usize::from(slot))?.as_bytes())
}

pub fn digest(archive: &[u8]) -> Option<&'static CStr> {
    FILES
        .iter()
        .find(|entry| {
            entry.kind != Kind::Required
                && entry.path.to_bytes().strip_prefix(b"missions/") == Some(archive)
        })
        .map(|entry| entry.sha)
}

pub fn matches(archive: &[u8], sha: &[u8]) -> bool {
    digest(archive).is_some_and(|expected| expected.to_bytes() == sha)
}

#[cfg(any(test, not(feature = "module-tests")))]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Status {
    Original,
    Custom,
    Unavailable,
    Invalid,
}

#[cfg(any(test, not(feature = "module-tests")))]
impl Entry {
    /// An absent map or loading picture is acceptable. Two directory entries
    /// differing only in case make the input ambiguous, even for these files.
    pub fn status(&self, found: i32, actual: &[u8]) -> Status {
        match found {
            1 if self.sha.to_bytes() == actual => Status::Original,
            1 if self.kind != Kind::Required => Status::Custom,
            0 if matches!(self.kind, Kind::Archive | Kind::Loading) => Status::Unavailable,
            _ => Status::Invalid,
        }
    }
}

#[cfg(any(test, not(feature = "module-tests")))]
pub const INVALID_HEADER: &CStr = c"INVALID PC MISSION HEADER.";

/// A selected file may have changed since startup. Recheck its PC control
/// record, allowing trailing bytes from editors that count the header
/// separately. The resource loaders validate the nested contents.
#[cfg(any(test, not(feature = "module-tests")))]
pub fn mission_problem(header: &[u8; 24], size: i64) -> Option<&'static CStr> {
    if &header[..4] != b"LRTC" || header[4..8] != 24u32.to_le_bytes() {
        return Some(INVALID_HEADER);
    }
    let declared: i64 = header[12..]
        .as_chunks::<4>()
        .0
        .iter()
        .map(|&word| i64::from(u32::from_le_bytes(word)))
        .sum();
    (!(24..=size).contains(&declared)).then_some(c"INCOMPLETE PC MISSION FILE.")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn pc_slots_resolve_to_archives_without_changing_save_captions() {
        for (campaign, names) in [
            (false, &["Slim", "Conft", "Hk", "Ovmp", "Mp", "Joke"][..]),
            (
                true,
                &["M2c", "M3a", "M3b", "Ov", "M1a1", "Un", "Lax1", "M4a1"][..],
            ),
        ] {
            for (i, name) in names.iter().enumerate() {
                let name = name.as_bytes();
                assert_eq!(archive(campaign, i as u8, false).unwrap().to_bytes(), name);
                assert_eq!(
                    canonical(&name.to_ascii_uppercase()).unwrap().to_bytes(),
                    name
                );
            }
            assert_eq!(archive(campaign, names.len() as u8, false), None);
            assert_eq!(archive(campaign, 255, false), None);
        }
        assert_eq!(archive(true, 6, true), Some(c"Lax2"));
        assert_eq!(canonical(b"lAX2"), Some(c"Lax2"));
        assert_eq!(canonical(b"GlblData"), None);
        assert_eq!(canonical(b"LDJK.BMP"), None);
    }

    #[test]
    fn exact_recording_identity_and_boot_policy() {
        assert_eq!(FILES.len(), 33);
        assert_eq!(FILES.iter().filter(|x| x.kind == Kind::Archive).count(), 15);
        for (i, item) in FILES.iter().enumerate() {
            assert!(FILES[..i].iter().all(|other| other.path != item.path));
            let sha = item.sha.to_bytes();
            assert_eq!(sha.len(), 64);
            assert!(sha.iter().all(u8::is_ascii_hexdigit));
            assert_eq!(item.status(1, sha), Status::Original);
            assert_eq!(item.status(-1, sha), Status::Invalid);
            let name = item.path.to_bytes();
            if let Some(archive) = name.strip_prefix(b"missions/") {
                assert!(matches(archive, sha));
                assert!(!matches(archive, &sha[1..]));
                assert_eq!(item.status(1, b"custom"), Status::Custom);
                let missing = if matches!(archive, b"GlblData" | b"Legal_E.BMP") {
                    Status::Invalid
                } else {
                    Status::Unavailable
                };
                assert_eq!(item.status(0, b""), missing);
            } else {
                assert_eq!(name, b"febmp.bin");
                assert_eq!(item.status(1, b"custom"), Status::Invalid);
                assert_eq!(item.status(0, b""), Status::Invalid);
            }
            assert!(!matches(name, sha));
        }
        let sha = digest(b"Lax2").unwrap().to_bytes();
        assert!(!matches(b"lax2", sha));
        assert!(!matches(b"Lax1", sha));
        assert!(!matches(b"unknown", b""));
    }

    #[test]
    fn mission_lengths_do_not_wrap_and_allow_extra_bytes() {
        let mut header = [0; 24];
        let invalid = Some(c"INVALID PC MISSION HEADER.");
        let incomplete = Some(c"INCOMPLETE PC MISSION FILE.");
        header[..4].copy_from_slice(b"LRTC");
        assert_eq!(mission_problem(&header, 24), invalid);
        header[4] = 24;
        assert_eq!(mission_problem(&header, 24), incomplete);
        header[12] = 12;
        header[16] = 10;
        header[20] = 2;
        assert_eq!(mission_problem(&header, -1), incomplete);
        assert_eq!(mission_problem(&header, 23), incomplete);
        assert_eq!(mission_problem(&header, 24), None);
        assert_eq!(mission_problem(&header, 2048), None);
        header[16..20].fill(255);
        header[12] = 23;
        assert_eq!(mission_problem(&header, 24), incomplete);
        assert_eq!(mission_problem(&header, (1i64 << 32) + 24), None);
    }
}
