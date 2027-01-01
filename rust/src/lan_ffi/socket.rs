//! The lobby owns the local sockets and transfers them to play with a
//! single pinned peer. System name lookup never blocks the menu thread.
use super::{Failure, MAX_PACKET, Result};
use crate::lan::address::Address;
use alloc::vec::Vec;
use core::{
    ffi::{CStr, c_char, c_void},
    net::{IpAddr, Ipv4Addr, Ipv6Addr},
    ptr::NonNull,
};

/// FcLanAddress in platform/lan.h. Only bytes in network order and a
/// local interface index cross the boundary, never a native sockaddr.
#[derive(Clone, Copy, Default)]
#[repr(C)]
struct Raw {
    bytes: [u8; 16],
    scope: u32,
    family: u32,
}

impl Raw {
    fn from_address(a: Address) -> Self {
        let mut bytes = [0; 16];
        let family = match a.ip {
            IpAddr::V4(ip) => {
                bytes[..4].copy_from_slice(&ip.octets());
                4
            }
            IpAddr::V6(ip) => {
                bytes = ip.octets();
                6
            }
        };
        Self {
            bytes,
            scope: a.scope,
            family,
        }
    }

    fn local(&self) -> Option<Address> {
        let ip = match self.family {
            4 => IpAddr::V4(Ipv4Addr::from(<[u8; 4]>::try_from(&self.bytes[..4]).ok()?)),
            6 => IpAddr::V6(Ipv6Addr::from(self.bytes)),
            _ => return None,
        };
        Address::local(ip, self.scope)
    }
}

unsafe extern "C" {
    fn fc_lan_rules() -> u64;
    fn fc_lan_open(port: u16) -> *mut c_void;
    fn fc_lan_close(handle: *mut c_void);
    fn fc_lan_addresses(handle: *mut c_void, ips: *mut Raw, capacity: u32) -> i32;
    fn fc_lan_resolve(name: *const c_char) -> *mut c_void;
    fn fc_lan_poll(query: *mut c_void, ips: *mut Raw, capacity: u32) -> i32;
    fn fc_lan_cancel(query: *mut c_void);
    fn fc_lan_send(
        handle: *mut c_void,
        ip: *const Raw,
        port: u16,
        data: *const u8,
        size: u32,
    ) -> i32;
    fn fc_lan_recv(
        handle: *mut c_void,
        ip: *mut Raw,
        port: *mut u16,
        data: *mut u8,
        cap: u32,
    ) -> i32;
}

pub(super) fn source_id() -> u64 {
    // SAFETY: this reads the constant desktop source identifier by value.
    unsafe { fc_lan_rules() }
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) struct Endpoint {
    pub ip: Address,
    pub port: u16,
}

pub(super) struct Lookup(NonNull<c_void>);

impl Lookup {
    pub fn start(name: &CStr) -> Result<Self> {
        // SAFETY: the worker copies this name before returning.
        NonNull::new(unsafe { fc_lan_resolve(name.as_ptr()) })
            .map(Self)
            .ok_or(Failure::Lookup)
    }

    pub fn poll(&self) -> Result<Option<Vec<Address>>> {
        let mut raw = [Raw::default(); 32];
        // SAFETY: the request stays live and the buffer has room for capacity entries.
        let n = unsafe { fc_lan_poll(self.0.as_ptr(), raw.as_mut_ptr(), raw.len() as u32) };
        if n == 0 {
            return Ok(None);
        }
        let answers: Vec<_> = raw
            .get(..n as usize)
            .ok_or(Failure::Lookup)?
            .iter()
            .filter_map(Raw::local)
            .collect();
        if answers.is_empty() {
            return Err(Failure::Lookup);
        }
        Ok(Some(answers))
    }
}

impl Drop for Lookup {
    fn drop(&mut self) {
        // SAFETY: release the menu's reference even on Cancel or timeout.
        unsafe { fc_lan_cancel(self.0.as_ptr()) };
    }
}

pub(super) struct Socket(NonNull<c_void>);

// SAFETY: the C allocation owns a socket, with no borrowed data or
// thread-local state. All operations require exclusive access to it.
unsafe impl Send for Socket {}

impl Drop for Socket {
    fn drop(&mut self) {
        // SAFETY: there is exactly one owner of this allocation.
        unsafe { fc_lan_close(self.0.as_ptr()) };
    }
}

impl Socket {
    pub fn open(host: bool) -> Option<Self> {
        // SAFETY: successful calls transfer an initialized socket handle.
        NonNull::new(unsafe { fc_lan_open(if host { crate::lan::address::PORT } else { 0 }) })
            .map(Self)
    }

    pub fn addresses(&mut self) -> Vec<Address> {
        let mut ips = [Raw::default(); 32];
        // SAFETY: ips has capacity for the supplied number of Raw elements.
        let n = unsafe { fc_lan_addresses(self.0.as_ptr(), ips.as_mut_ptr(), ips.len() as u32) };
        let mut visible: Vec<_> = ips[..(n.max(0) as usize).min(ips.len())]
            .iter()
            .filter_map(Raw::local)
            .collect();
        // Prefer normal home subnets to a link-local or container bridge address.
        visible.sort_by_key(|a| match a.ip {
            IpAddr::V4(ip) if ip.octets()[..2] == [192, 168] => 0,
            IpAddr::V4(ip) if ip.octets()[0] == 10 => 1,
            IpAddr::V4(ip) if ip.is_private() => 2,
            IpAddr::V6(ip) if ip.is_unique_local() => 3,
            _ => 4,
        });
        visible
    }

    pub fn send_to(&mut self, peer: Endpoint, packet: &[u8]) -> Result<bool> {
        if peer.ip.needs_scope() || peer.port == 0 || !(1..=MAX_PACKET).contains(&packet.len()) {
            return Err(Failure::Invalid);
        }
        // SAFETY: the platform borrows this initialized slice only during send.
        match unsafe {
            fc_lan_send(
                self.0.as_ptr(),
                &Raw::from_address(peer.ip),
                peer.port,
                packet.as_ptr(),
                packet.len() as u32,
            )
        } {
            0 => Ok(false),
            1 => Ok(true),
            -2 => Err(Failure::Route),
            _ => Err(Failure::Disconnected),
        }
    }

    pub fn read(&mut self, buffer: &mut [u8]) -> Result<Option<(Endpoint, usize)>> {
        let mut ip = Raw::default();
        let mut port = 0;
        let len = buffer.len().min(MAX_PACKET);
        // SAFETY: length is bounded by the writable slice, and address and
        // port are disjoint outputs. Truncated packets are discarded by C.
        let n = unsafe {
            fc_lan_recv(
                self.0.as_ptr(),
                &mut ip,
                &mut port,
                buffer.as_mut_ptr(),
                len as u32,
            )
        };
        if n < 0 || n as usize > len {
            return Err(Failure::Disconnected);
        }
        Ok(ip
            .local()
            .filter(|a| !a.needs_scope() && n > 0 && port != 0)
            .map(|ip| (Endpoint { ip, port }, n as usize)))
    }
}
