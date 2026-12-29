//! Direct LAN invitations. Numeric destinations and system resolver
//! answers use the same local-only rule, regardless of address family.
use alloc::{ffi::CString, vec::Vec};
use core::net::{IpAddr, Ipv6Addr};

pub const PORT: u16 = 32998;
pub const LIMIT: usize = 254;

/// One local suggestion, never a connection request. Keep the entered
/// name (including an IPv6 scope) rather than the result of a lookup.
pub type Saved = [u8; LIMIT + 2];

pub fn remember(text: &str) -> Option<Saved> {
    parse(text)?;
    let mut bytes = [0; LIMIT + 2];
    bytes[0] = 1;
    bytes[1..=text.len()].copy_from_slice(text.as_bytes());
    Some(bytes)
}

pub fn recall(bytes: &Saved) -> Option<&str> {
    let end = bytes[1..].iter().position(|&b| b == 0)? + 1;
    let text = core::str::from_utf8(&bytes[1..end]).ok()?;
    (remember(text)? == *bytes).then_some(text)
}

#[test]
fn address_history_requires_a_complete_valid_local_entry() {
    for text in ["::1", "Host.local.", "192.168.10.2", "[fe80::12%3]"] {
        let mut bytes = remember(text).unwrap();
        assert_eq!(recall(&bytes), Some(text));
        bytes[255] = 1;
        assert_eq!(recall(&bytes), None);
    }
    assert_eq!(recall(&[0; 256]), None);
    assert_eq!(recall(&[1; 256]), None);
    assert!(remember("example.local:12").is_none());
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Address {
    pub ip: IpAddr,
    pub scope: u32,
}

impl Address {
    pub fn local(ip: IpAddr, scope: u32) -> Option<Self> {
        let local = match ip {
            IpAddr::V4(a) => {
                scope == 0
                    && (a.is_private() || a.is_loopback() || a.is_link_local())
                    && a.octets()[3] != 255
            }
            IpAddr::V6(a) => {
                a.is_unicast_link_local()
                    || (scope == 0 && (a.is_unique_local() || a.is_loopback()))
            }
        };
        local.then_some(Self { ip, scope })
    }

    pub fn needs_scope(self) -> bool {
        matches!(self.ip, IpAddr::V6(v6) if v6.is_unicast_link_local()) && self.scope == 0
    }
}

/// A host interface number means nothing on a different computer. For
/// unscoped link-local destinations try the guest's own interfaces.
pub fn destinations(candidates: &[Address], interfaces: &[Address]) -> Vec<Address> {
    let mut out = Vec::new();
    let mut add = |a| {
        if out.len() < 32 && !out.contains(&a) {
            out.push(a);
        }
    };
    for &a in candidates {
        if a.needs_scope() {
            for scope in interfaces.iter().map(|v| v.scope).filter(|&s| s != 0) {
                add(Address { scope, ..a });
            }
        } else {
            add(a);
        }
    }
    out
}

#[derive(Debug, PartialEq, Eq)]
pub enum Host {
    Literal(Address),
    Name(CString),
}

pub fn accepts(bytes: &[u8]) -> bool {
    bytes
        .iter()
        .all(|b| b.is_ascii_alphanumeric() || b".-:%[]".contains(b))
}

pub fn parse(input: &str) -> Option<Host> {
    if input.is_empty() || input.len() > LIMIT || !accepts(input.as_bytes()) {
        return None;
    }
    if let Ok(ip) = input.parse::<IpAddr>() {
        return Address::local(ip, 0).map(Host::Literal);
    }
    if input.contains(':') {
        let bare = match input.strip_prefix('[') {
            Some(part) => part.strip_suffix(']')?,
            None => input,
        };
        let (ip, scope) = match bare.split_once('%') {
            Some((v, zone)) => (v, zone.parse::<core::num::NonZeroU32>().ok()?.get()),
            None => (bare, 0),
        };
        return Address::local(IpAddr::V6(ip.parse::<Ipv6Addr>().ok()?), scope).map(Host::Literal);
    }
    // Reject malformed numeric literals before reaching resolvers which
    // also understand shortened, octal or integer forms of IPv4.
    let name = input.strip_suffix('.').unwrap_or(input);
    let numeric = |label: &str| match label
        .strip_prefix("0x")
        .or_else(|| label.strip_prefix("0X"))
    {
        Some(hex) => hex.bytes().all(|b| b.is_ascii_hexdigit()),
        None => label.bytes().all(|b| b.is_ascii_digit()),
    };
    if name.len() > 253 || name.split('.').all(numeric) {
        return None;
    }
    for label in name.split('.') {
        if !(1..=63).contains(&label.len())
            || label.starts_with('-')
            || label.ends_with('-')
            || !label
                .bytes()
                .all(|b| b.is_ascii_alphanumeric() || b == b'-')
        {
            return None;
        }
    }
    Some(Host::Name(CString::new(input).ok()?))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn literal(text: &str) -> Address {
        let Some(Host::Literal(a)) = parse(text) else {
            panic!("{text}")
        };
        a
    }

    #[test]
    fn local_addresses_and_names() {
        assert_eq!(PORT, 32998);
        for text in [
            "127.0.0.1",
            "192.168.10.2",
            "172.31.0.1",
            "10.20.30.40",
            "169.254.5.8",
            "::1",
            "fc00::1",
            "fd01:2::3",
            "fe80::17",
        ] {
            assert_eq!(literal(text).ip.to_string(), text);
        }
        assert_eq!(literal("[fe80::1%12]"), literal("fe80::1%12"));
        for text in ["localhost", "pilot-2.local", "Game-Room.local.", "alpha4"] {
            assert_eq!(parse(text), Some(Host::Name(CString::new(text).unwrap())));
        }
    }

    #[test]
    fn reject_public_addresses_ports_and_bad_names() {
        for text in [
            "",
            "000.0.0.1",
            "127.1",
            "0x7f.1",
            "0X7F000001",
            "10.0.0.1 ",
            "10.0.0.01",
            "10.0.0.256",
            "10.0.0.1:12",
            "1.2.3.4",
            "172.32.0.2",
            "224.0.0.1",
            "10.0.0.255",
            "255.255.255.255",
            "0.0.0.0",
            "::",
            "::ffff:192.168.1.1",
            "ff02::1",
            "2001:db8::1",
            "[::1]:32998",
            "fe80::1%0",
            "fe80::1%",
            "::1%7",
            ".",
            "a-.b",
            "-a",
            ".host",
            "a..b",
            "host:80",
            "user@pc",
            "http://host/",
            "abc%1",
            "foo..",
            "name\0.local",
            &"a".repeat(64),
            &"hi.".repeat(85),
        ] {
            assert_eq!(parse(text), None, "{text}");
        }
        for text in ["8.8.8.8", "2001:db8::1", "ff02::1"] {
            assert_eq!(Address::local(text.parse().unwrap(), 0), None);
        }
    }

    #[test]
    fn use_each_local_zone_once_unless_pinned() {
        let local = [
            literal("fe80::1%2"),
            literal("fe80::2%2"),
            literal("fe80::3%9"),
            literal("10.0.0.1"),
        ];
        let peer = literal("fe80::7");
        let v4 = literal("192.168.1.1");
        assert!(destinations(&[peer], &[]).is_empty());
        assert_eq!(
            destinations(&[peer, v4, peer, v4], &local),
            [literal("fe80::7%2"), literal("fe80::7%9"), v4]
        );
        assert_eq!(
            destinations(&[literal("fe80::7%9")], &local),
            [literal("fe80::7%9")]
        );
    }
}
