//! A probe has neither gameplay commands nor an assigned seat. The guest
//! echoes its own request ID until the host grants one fresh match ID.
//! These IDs reject stale matches. They do not authenticate a LAN peer.
use super::{Failure, PROTOCOL, Result};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Greeting {
    pub request: u64,
    pub token: u64,
    pub rules: u64,
    pub version: u8,
}

impl Greeting {
    pub fn packet(self) -> [u8; 32] {
        let mut bytes = [0; 32];
        bytes[..4].copy_from_slice(b"OFCH");
        bytes[4] = self.version;
        bytes[8..16].copy_from_slice(&self.request.to_le_bytes());
        bytes[16..24].copy_from_slice(&self.token.to_le_bytes());
        bytes[24..32].copy_from_slice(&self.rules.to_le_bytes());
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
            rules: word(24),
        };
        (greeting.request != 0).then_some(greeting)
    }
    pub fn compatible(self, local: u64) -> Result<()> {
        if self.version != PROTOCOL || self.rules != local || local == 0 {
            Err(Failure::Version)
        } else {
            Ok(())
        }
    }
}

#[test]
fn the_same_code_on_different_machines_can_greet_each_other() {
    let a = Greeting {
        request: 23456,
        token: 0,
        rules: 123,
        version: PROTOCOL,
    };
    let mut packet = a.packet();
    assert_eq!(Greeting::read(&packet), Some(a));
    assert_eq!(a.compatible(123), Ok(()));
    assert_eq!(a.compatible(0), Err(Failure::Version));
    assert_eq!(a.compatible(122), Err(Failure::Version));
    packet[4] += 1;
    assert_eq!(
        Greeting::read(&packet).unwrap().compatible(123),
        Err(Failure::Version)
    );
    packet[7] = 7;
    assert!(Greeting::read(&packet).is_none());
    assert!(Greeting::read(&a.packet()[..31]).is_none());
    assert!(Greeting::read(&Greeting { request: 0, ..a }.packet()).is_none());
}
