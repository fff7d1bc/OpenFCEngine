//! A probe has neither gameplay commands nor an assigned seat. The guest
//! echoes its own request ID until the host grants one fresh match ID.
//! These IDs reject stale matches. They do not authenticate a LAN peer.
use super::{Failure, PROTOCOL, Result};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Greeting {
    pub request: u64,
    pub token: u64,
    /// Fingerprint of the Rust source inventory, including tests and comments.
    pub source_id: u64,
    pub version: u8,
}

impl Greeting {
    pub fn packet(self) -> [u8; 32] {
        let mut bytes = [0; 32];
        bytes[..4].copy_from_slice(b"OFCH");
        bytes[4] = self.version;
        bytes[8..16].copy_from_slice(&self.request.to_le_bytes());
        bytes[16..24].copy_from_slice(&self.token.to_le_bytes());
        bytes[24..32].copy_from_slice(&self.source_id.to_le_bytes());
        bytes
    }
    pub fn read(bytes: &[u8]) -> Option<Self> {
        if bytes.len() != 32 || &bytes[..4] != b"OFCH" || bytes[5..8] != [0; 3] {
            return None;
        }
        let word = |offset| u64::from_le_bytes(bytes[offset..offset + 8].try_into().unwrap());
        let greeting = Self {
            version: bytes[4],
            request: word(8),
            token: word(16),
            source_id: word(24),
        };
        (greeting.request != 0).then_some(greeting)
    }

    /// Packet layouts must agree. The source ID alone cannot distinguish
    /// changes to simulation rules from edits to a comment.
    pub fn needs_build_review(self, local: u64) -> Result<bool> {
        if self.version != PROTOCOL || self.source_id == 0 || local == 0 {
            return Err(Failure::Version);
        }
        Ok(self.source_id != local)
    }
}

#[test]
fn only_known_builds_on_the_same_protocol_can_choose_to_play() {
    let a = Greeting {
        request: 23456,
        token: 0,
        source_id: 123,
        version: PROTOCOL,
    };
    assert_eq!(a.needs_build_review(123), Ok(false));
    assert_eq!(a.needs_build_review(122), Ok(true));
    assert_eq!(a.needs_build_review(0), Err(Failure::Version));
    let unknown = Greeting { source_id: 0, ..a };
    assert_eq!(unknown.needs_build_review(123), Err(Failure::Version));
    for version in [PROTOCOL - 1, PROTOCOL + 1] {
        let other = Greeting { version, ..a };
        assert_eq!(other.needs_build_review(123), Err(Failure::Version));
        assert_eq!(other.needs_build_review(122), Err(Failure::Version));
    }
}

#[test]
fn greeting_keeps_the_protocol_four_layout_and_checks_reserved_bytes() {
    let a = Greeting {
        request: 23456,
        token: 0,
        source_id: 123,
        version: PROTOCOL,
    };
    let mut packet = a.packet();
    assert_eq!(&packet[..8], b"OFCH\x04\0\0\0");
    assert_eq!(&packet[24..], &123u64.to_le_bytes());
    assert_eq!(Greeting::read(&packet), Some(a));
    packet[7] = 7;
    assert!(Greeting::read(&packet).is_none());
    assert!(Greeting::read(&a.packet()[..31]).is_none());
    assert!(Greeting::read(&Greeting { request: 0, ..a }.packet()).is_none());
}
