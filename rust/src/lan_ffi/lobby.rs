//! Keep the pending socket on the menu stack. Only two confirmations of
//! the same offer can move it to the game. The queue retains any unacked
//! final vote when an early archive setup arrives in that same datagram.
use super::{
    socket::{self, Endpoint, Lookup, Socket},
    *,
};
use crate::{
    lan::{
        PROTOCOL,
        address::{self, Address, Host},
        greeting::Greeting,
        lobby::{
            Choice, Edit, Room, VISIT, View,
            quality::{Quality, Reading},
        },
        setup::{Kit, Settings},
    },
    maps::chooser::Digest,
    maps_ffi::chooser::{self, LanMap},
    profile::progress::ASSAULT,
    stock, stock_ffi,
};
use alloc::vec::Vec;

const RETRY_MS: u64 = 200;

fn stock_maps() -> Result<u8> {
    let mut actual = [0; 65];
    let matches = |entry: &stock::Entry, buf: &mut [u8; 65]| {
        stock_ffi::launch::identity(entry.path, buf) && entry.sha.to_bytes() == &buf[..64]
    };
    let mut mask = 0;
    for entry in stock::FILES {
        if entry.kind == stock::Kind::Shared && !matches(entry, &mut actual) {
            return Err(Failure::Shared);
        }
        let Some(file) = entry.path.to_bytes().strip_prefix(b"missions/") else {
            continue;
        };
        if let Some(slot) = ASSAULT
            .iter()
            .position(|name| file.eq_ignore_ascii_case(name.as_bytes()))
            && matches(entry, &mut actual)
        {
            mask |= 1 << slot;
        }
    }
    Ok(mask)
}

struct Session {
    queue: Queue,
    quality: Quality,
    remote: Endpoint,
    greeting: Greeting,
    // Keep consent with this connection. A new guest gets a new check,
    // even if the previous guest used the same build and address.
    pending_build: Option<u64>,
    heard: u64,
    confirmed: bool,
}

enum Target {
    Listen,
    LookingUp(Lookup),
    Join(Vec<Address>),
}

impl Target {
    fn join(socket: &mut Socket, ips: &[Address]) -> Result<Self> {
        let interfaces = if ips.iter().any(|ip| ip.needs_scope()) {
            socket.addresses()
        } else {
            Vec::new()
        };
        let addresses = address::destinations(ips, &interfaces);
        if addresses.is_empty() {
            return Err(Failure::Route);
        }
        Ok(Self::Join(addresses))
    }

    fn hosting(&self) -> bool {
        matches!(self, Self::Listen)
    }
}

pub(crate) struct Lobby {
    socket: Socket,
    pub addresses: Vec<Address>,
    pub maps: Vec<LanMap>,
    target: Target,
    source_id: u64,
    request: u64,
    began: u64,
    next: u64,
    session: Option<Session>,
    room: Room,
}

impl Lobby {
    pub fn hosting(&self) -> bool {
        self.target.hosting()
    }

    pub fn open(remote: Option<Host>, kit: Kit) -> Result<Self> {
        let source_id = socket::source_id();
        if source_id == 0 {
            return Err(Failure::Version);
        }
        let room = Room::new(remote.is_none(), kit, stock_maps()?)?;
        // Validate and hash local entries before starting any network timeout.
        // Polling an offer then needs only an in-memory lookup.
        let maps = chooser::lan_maps();
        let mut socket = Socket::open(remote.is_none()).ok_or(Failure::Socket)?;
        let (target, addresses) = match remote {
            None => (Target::Listen, socket.addresses()),
            Some(Host::Literal(ip)) => (Target::join(&mut socket, &[ip])?, alloc::vec![ip]),
            Some(Host::Name(name)) => (Target::LookingUp(Lookup::start(&name)?), Vec::new()),
        };
        crate::log!(
            "lan lobby host={} version={PROTOCOL} rules={source_id:016x} port={}",
            u8::from(target.hosting()),
            address::PORT
        );
        Ok(Self {
            socket,
            room,
            maps,
            addresses,
            source_id,
            target,
            request: sdl_ffi::counter().max(1),
            began: sdl_ffi::ticks(),
            next: 0,
            session: None,
        })
    }

    pub fn snapshot(&self) -> View {
        self.room.snapshot()
    }

    pub fn ping(&self) -> Option<Reading> {
        self.session.as_ref()?.quality.reading()
    }

    fn publish(&mut self, changed: bool) -> Result<()> {
        if changed && let Some(s) = &mut self.session {
            s.queue.push(self.room.update()?)?;
        }
        Ok(())
    }

    pub fn edit(&mut self, choice: Choice, edit: Edit) -> Result<()> {
        let changed = self.room.apply(choice, edit)?;
        self.publish(changed)
    }

    pub fn custom(&mut self, digest: Digest) -> Result<()> {
        if !self.maps.iter().any(|m| m.digest == digest) {
            return Err(Failure::Invalid);
        }
        let changed = self.room.custom(digest)?;
        self.publish(changed)
    }

    pub fn needs_build_review(&self) -> bool {
        self.session
            .as_ref()
            .is_some_and(|s| s.pending_build.is_some())
    }

    pub fn play_anyway(&mut self) -> Result<()> {
        let s = self.session.as_mut().ok_or(Failure::Unexpected)?;
        let other = s.pending_build.take().ok_or(Failure::Unexpected)?;
        crate::log!("lan build accepted peer={other:016x}");
        self.ready()
    }

    pub fn ready(&mut self) -> Result<()> {
        let s = self.session.as_mut().ok_or(Failure::Unexpected)?;
        if s.pending_build.is_some() {
            return Err(Failure::Unexpected);
        }
        let v = self.room.snapshot();
        s.queue.push(if v.ready[v.pilot as usize] {
            self.room.withdraw()?
        } else {
            self.room.ready()?
        })
    }

    fn introduce(&mut self, from: Endpoint, greeting: Greeting, now: u64) -> Result<()> {
        let host = self.target.hosting();
        let (reply, review) = if host {
            if greeting.token != 0 {
                return Ok(());
            }
            let response = Greeting {
                request: greeting.request,
                token: sdl_ffi::counter().max(1),
                source_id: self.source_id,
                version: PROTOCOL,
            };
            let Ok(review) = greeting.needs_build_review(self.source_id) else {
                // Tell that guest why it cannot join, without reserving the seat.
                self.socket.send_to(from, &response.packet())?;
                return Ok(());
            };
            (response, review)
        } else {
            let Target::Join(candidates) = &self.target else {
                return Ok(());
            };
            if from.port != address::PORT
                || !candidates.contains(&from.ip)
                || greeting.request != self.request
                || greeting.token == 0
            {
                return Ok(());
            }
            let review = greeting.needs_build_review(self.source_id)?;
            // From here on pin the chosen address, port and session token.
            self.addresses.clear();
            self.addresses.push(from.ip);
            (greeting, review)
        };
        let mut queue = Queue::new(reply.token, u8::from(!host))?;
        queue.push(self.room.update()?)?;
        self.next = 0;
        self.session = Some(Session {
            queue,
            quality: Quality::default(),
            remote: from,
            greeting: reply,
            pending_build: review.then_some(greeting.source_id),
            heard: now,
            confirmed: false,
        });
        Ok(())
    }

    fn guest_left(&mut self, reason: Failure) -> Result<bool> {
        if !self.target.hosting() {
            return Err(reason);
        }
        self.room.release_guest()?;
        // Discard the queue (including unacknowledged Ready), token and
        // endpoint together. Keep the listening socket and local choices.
        self.session = None;
        crate::log!("lan guest left reason={reason:?}");
        Ok(false)
    }

    pub fn poll(&mut self) -> Result<bool> {
        let now = sdl_ffi::ticks();
        if let Target::LookingUp(query) = &self.target {
            let Some(answers) = query.poll()? else {
                if now.saturating_sub(self.began) >= TIMEOUT_MS {
                    return Err(Failure::Lookup);
                }
                return Ok(false);
            };
            self.target = Target::join(&mut self.socket, &answers)?;
            self.began = now;
        }
        let mut packet = [0; MAX_PACKET];
        for _ in 0..16 {
            let Some((from, n)) = self.socket.read(&mut packet)? else {
                break;
            };
            if let Some(s) = &mut self.session {
                if from != s.remote {
                    continue;
                }
                if s.queue.receive(&packet[..n])? {
                    if !s.confirmed
                        && let Some(other) = s.pending_build
                    {
                        crate::log!("lan build differs peer={other:016x}");
                    }
                    s.heard = now;
                    s.confirmed = true;
                } else if s.confirmed
                    && let Some(reply) = s.quality.receive(now, s.greeting.token, &packet[..n])
                {
                    // A ping never keeps a lobby alive or owns a reliable slot.
                    let _ = self.socket.send_to(from, &reply);
                }
            } else if let Some(g) = Greeting::read(&packet[..n]) {
                self.introduce(from, g, now)?;
            }
        }
        // A slow frame may leave the guest's first offer in the socket.
        // Read it before expiring an otherwise unconfirmed reservation.
        if self.target.hosting()
            && self
                .session
                .as_ref()
                .is_some_and(|s| !s.confirmed && now.saturating_sub(s.heard) >= 5 * RETRY_MS)
        {
            self.session = None;
        }
        if let Some(s) = &mut self.session {
            if now.saturating_sub(s.heard) >= TIMEOUT_MS {
                // Earlier hosts answered a different build's greeting but
                // never opened a queue. A lost reply can look the same.
                if !self.target.hosting() && !s.confirmed && s.pending_build.is_some() {
                    return Err(Failure::NoBuildReply);
                }
                return self.guest_left(Failure::Timeout);
            }
            if self.target.hosting() && !s.confirmed && now >= self.next {
                self.socket.send_to(s.remote, &s.greeting.packet())?;
                self.next = now + RETRY_MS;
            }
            while !self.room.committed() {
                if let Some(lock) = self.room.confirm()? {
                    s.queue.push(lock)?;
                    if self.room.committed() {
                        break;
                    }
                }
                let Some(item) = s.queue.pop() else {
                    break;
                };
                match self.room.receive(item) {
                    Err(reason @ Failure::Disconnected) => return self.guest_left(reason),
                    result => result?,
                }
                if item.kind == Kind::Offer
                    && !self.target.hosting()
                    && let Some(reply) = self
                        .room
                        .check_custom(|key| self.maps.iter().any(|m| m.digest == key))?
                {
                    s.queue.push(reply)?;
                }
            }
            let n = s.queue.packet(now, &mut packet);
            if n > 0 && self.socket.send_to(s.remote, &packet[..n])? {
                s.queue.mark_sent(now);
            }
            if s.confirmed
                && !self.room.committed()
                && let Some(probe) = s.quality.tick(now, s.greeting.token)
            {
                let _ = self.socket.send_to(s.remote, &probe);
            }
        } else if let Target::Join(candidates) = &self.target {
            if now.saturating_sub(self.began) >= TIMEOUT_MS {
                return Err(Failure::Timeout);
            }
            if now >= self.next {
                let hello = Greeting {
                    request: self.request,
                    token: 0,
                    source_id: self.source_id,
                    version: PROTOCOL,
                };
                let packet = hello.packet();
                let mut reachable = false;
                let mut failure = Failure::Route;
                for &ip in candidates {
                    let host = Endpoint {
                        ip,
                        port: address::PORT,
                    };
                    match self.socket.send_to(host, &packet) {
                        Ok(_) => reachable = true,
                        // A stale interface or an unsupported family
                        // need not prevent another address from working.
                        Err(Failure::Route) => {}
                        Err(Failure::Disconnected) => failure = Failure::Disconnected,
                        Err(e) => return Err(e),
                    }
                }
                if !reachable {
                    return Err(failure);
                }
                self.next = now + RETRY_MS;
            }
        }
        Ok(self.room.committed())
    }

    pub fn leave(&mut self) {
        if let Some(s) = &mut self.session
            && let Ok(msg) = Item::new(Kind::Cancel, VISIT, 0, &[])
            && s.queue.push(msg).is_ok()
        {
            let mut packet = [0; MAX_PACKET];
            let n = s.queue.packet(sdl_ffi::ticks(), &mut packet);
            if n > 0 {
                let _ = self.socket.send_to(s.remote, &packet[..n]);
            }
        }
    }

    pub fn into_match(self) -> Result<(Peer, Settings)> {
        let view = self.room.snapshot();
        if !self.room.committed() || view.stock != [true; 2] || !view.joined {
            return Err(Failure::Unexpected);
        }
        let s = self.session.ok_or(Failure::Unexpected)?;
        if s.pending_build.is_some() {
            return Err(Failure::Unexpected);
        }
        let peer = Peer {
            queue: s.queue,
            pilot: view.pilot,
            host: self.target.hosting(),
            port: Box::new(Connected {
                socket: self.socket,
                remote: s.remote,
                room: self.room,
                maps: self.maps,
                addresses: self.addresses,
                greeting: s.greeting,
                hosting: self.target.hosting(),
            }),
        };
        Ok((peer, view.settings))
    }
}

// A match borrows the lobby's open socket. Keep just the confirmed pair,
// not a lookup handle, so closing the board needs no second invitation.
struct Connected {
    addresses: Vec<Address>,
    maps: Vec<LanMap>,
    room: Room,
    greeting: Greeting,
    hosting: bool,

    pub socket: Socket,
    pub remote: Endpoint,
}

impl Port for Connected {
    fn resume(mut self: Box<Self>, queue: Queue, route: LobbyReturn) -> Option<Lobby> {
        let now = sdl_ffi::ticks();
        let target = if self.hosting {
            Target::Listen
        } else {
            Target::Join(alloc::vec![self.remote.ip])
        };
        let session = match route {
            LobbyReturn::Together => {
                self.room.reset_votes();
                crate::log!("lan lobby resumed host={}", u8::from(self.hosting));
                Some(Session {
                    queue,
                    quality: Quality::default(),
                    remote: self.remote,
                    greeting: self.greeting,
                    // This is the same pair that already launched a match.
                    pending_build: None,
                    heard: now,
                    confirmed: true,
                })
            }
            LobbyReturn::Waiting => {
                // Retain the listening socket and host choices only. A
                // new greeting gets its own token, queue and ping history.
                self.room.release_guest().ok()?;
                None
            }
        };
        Some(Lobby {
            socket: self.socket,
            room: self.room,
            maps: self.maps,
            addresses: self.addresses,
            target,
            // Both pilots keep the host's greeting, even on different builds.
            source_id: socket::source_id(),
            request: self.greeting.request,
            began: now,
            next: 0,
            session,
        })
    }
    fn send(&mut self, packet: &[u8]) -> Result<bool> {
        self.socket.send_to(self.remote, packet)
    }
    fn receive(&mut self, buffer: &mut [u8]) -> Result<usize> {
        match self.socket.read(buffer)? {
            Some((from, n)) if from == self.remote => Ok(n),
            _ => Ok(0),
        }
    }
}
