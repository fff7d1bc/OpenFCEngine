//! Connection owned by the game thread. A transfer borrows only the link.
//! Release it before pumping an event or calling a menu, which can reenter
//! the loader. No record view, file handle or SDL device crosses the link.
use crate::{
    exclusive::State,
    input_ffi,
    lan::{
        Failure, Item, Kind, Result,
        queue::{MAX_PACKET, Queue, timing::Timing},
        results::LobbyReturn,
    },
    lifecycle, sdl_ffi,
};
use alloc::boxed::Box;

pub(crate) mod lobby;
mod pause;
mod play;
mod results;
mod socket;
pub(crate) mod visit;
pub(crate) use visit::{reserve, reserved};
mod start;
pub(crate) use pause::{Pause, cancel, decision, prepare_pause, submit_vote, vote};
pub(crate) use play::{finish, map_clock, menu_clock, pass, ready, step};
pub(crate) use start::{archive, begin, close, limit, seed, taken};

/// Both operations are non-blocking. A busy port reports zero bytes on
/// receive or false on send. The link keeps outstanding messages.
pub(crate) trait Port: Send {
    fn resume(self: Box<Self>, _queue: Queue, _route: LobbyReturn) -> Option<lobby::Lobby> {
        None
    }
    fn send(&mut self, packet: &[u8]) -> Result<bool>;
    fn receive(&mut self, buffer: &mut [u8]) -> Result<usize>;
}

pub(crate) struct Peer {
    pub queue: Queue,
    pub pilot: u32,
    pub host: bool,
    pub port: Box<dyn Port>,
}

fn invitation() -> Option<Peer> {
    visit::take()
}

#[derive(Default)]
struct Visit {
    number: u32,
    seeds: u32,
    batches: u32,
    wanted: u32,
    sample: u32,
    playing: bool,
    pacing: crate::lan::pacing::Pacing,
    timing: Timing,
    load_since: Option<u64>,
    idle_poll: Option<u64>,
    controls: play::Controls,
    phase: u32,
    votes: pause::Votes,
    board: results::Board,
}

struct Link {
    peer: Peer,
    error: Option<Failure>,
    heard: u64,
    visit: Visit,
}

impl Link {
    fn new(peer: Peer) -> Result<Self> {
        if peer.pilot > 1 {
            return Err(Failure::Invalid);
        }
        Ok(Self {
            peer,
            error: None,
            heard: sdl_ffi::ticks(),
            visit: Visit::default(),
        })
    }

    fn poll(&mut self, now: u64) -> Result<()> {
        if let Some(reason) = self.error {
            return Err(reason);
        }
        let mut buffer = [0; MAX_PACKET];
        let mut accepted = 0;
        // Cap work per pump so incoming traffic cannot monopolize input.
        for _ in 0..16 {
            let n = self.peer.port.receive(&mut buffer)?;
            if n == 0 {
                break;
            }
            if n > MAX_PACKET {
                return Err(Failure::Invalid);
            }
            if self.peer.queue.receive(&buffer[..n])? {
                accepted += 1;
                self.heard = now;
                self.visit
                    .timing
                    .received(&self.peer.queue, crate::clock_ffi::now());
            }
        }
        if accepted != 0 {
            self.visit.timing.drained(accepted);
        }
        // A loader can spend the entire send window publishing batches
        // before it needs a reply. Observe an ordered close even then.
        if self.peer.queue.cancelled() {
            return Err(Failure::Disconnected);
        }
        self.flush(now, &mut buffer)
    }

    fn flush(&mut self, now: u64, buffer: &mut [u8; MAX_PACKET]) -> Result<()> {
        let n = self.peer.queue.packet(now, buffer);
        if n > 0 && self.peer.port.send(&buffer[..n])? {
            self.visit
                .timing
                .sent(&self.peer.queue, buffer, crate::clock_ffi::now());
            self.peer.queue.mark_sent(now);
        }
        Ok(())
    }
}

static ACTIVE: State<Option<Link>> = State::new(None);

fn change<T>(f: impl FnOnce(&mut Option<Link>) -> T) -> T {
    ACTIVE.try_with(f).expect("nested link operation")
}

fn link<T>(f: impl FnOnce(&mut Link) -> T) -> T {
    change(|state| f(state.as_mut().expect("active match")))
}

pub(crate) fn active() -> bool {
    change(|s| s.is_some())
}

pub(crate) fn failed() -> bool {
    change(|s| s.as_ref().is_some_and(|s| s.error.is_some()))
}

fn fail(reason: Failure) {
    let report = link(|s| {
        if s.error.is_some() {
            return None;
        }
        // A disappearing window cannot wait for the other pilot. Send a
        // single notice if the port and its ordered window still allow it.
        if let Ok(cancel) = Item::new(Kind::Cancel, s.visit.number, s.visit.sample, &[])
            && s.peer.queue.push(cancel).is_ok()
        {
            let _ = s.flush(sdl_ffi::ticks(), &mut [0; MAX_PACKET]);
        }
        s.error = Some(reason);
        Some((s.visit.number, s.visit.sample, s.peer.pilot))
    });
    if let Some((visit, sample, pilot)) = report {
        // A broken visit has no jointly accepted ending. Preserve the
        // prefix for diagnosis, never advertise it as a complete replay.
        // The window-close path has its own validated replay boundary.
        if !input_ffi::closing() && crate::capture_ffi::active::fc_capture_active() {
            crate::capture_ffi::fc_capture_fail();
        }
        visit::stopped(reason);
        crate::log!("lan stopped visit={visit} sample={sample} seat={pilot} reason={reason:?}");
    }
}

fn member() -> u32 {
    link(|s| s.peer.pilot)
}

fn host() -> bool {
    link(|s| s.peer.host)
}

fn sample() -> u32 {
    link(|s| s.visit.sample)
}

/// Only time actually spent waiting for missing decisions is excluded.
/// Do not subtract the ordinary cost of running an update or drawing it.
pub(crate) fn clock_offset(now: u64) -> u64 {
    change(|s| s.as_ref().map_or(0, |s| s.visit.pacing.offset(now)))
}

/// Service acknowledgements while the host is waiting for its next
/// simulation tick. A dropped turn should be retried on the network
/// deadline even when no new device sample is due.
pub(crate) fn between_turns() {
    let result = change(|state| {
        let Some(s) = state else { return Ok(false) };
        if !s.peer.host || !s.visit.playing || s.error.is_some() {
            return Ok(false);
        }
        let now = sdl_ffi::ticks();
        if s.visit.idle_poll == Some(now) {
            return Ok(false);
        }
        s.visit.idle_poll = Some(now);
        s.visit.timing.between_turns();
        s.poll(now)?;
        let v = &s.visit;
        Ok(v.phase == crate::mission::phase::PLAY && v.controls.host_overdue(v.sample))
    });
    // Pump devices only after releasing the link. Window callbacks can
    // close the match or reenter the loader.
    match result {
        Ok(true) => lifecycle::world(play::read_overdue_host).unwrap_or_else(fail),
        Ok(false) => {}
        Err(reason) => fail(reason),
    }
}

const TIMEOUT_MS: u64 = 5000;

fn wait<T>(f: impl FnMut(&mut Link) -> Result<Option<T>>) -> Result<T> {
    service(f, || Ok(()))
}

// Device callbacks may enter the loader. Never run one with Link borrowed.
// Keep a single cancellation and timeout window while sampling controls.
fn service<T>(
    mut f: impl FnMut(&mut Link) -> Result<Option<T>>,
    mut idle: impl FnMut() -> Result<()>,
) -> Result<T> {
    let start = sdl_ffi::ticks();
    let mut pump = start + 4;
    let mut arm_cancel = false;
    let mut waiting = None;
    let mut previous_poll = start;
    loop {
        let now = sdl_ffi::ticks();
        let reply = link(|s| {
            if waiting.is_some() {
                s.visit.timing.recheck(now.saturating_sub(previous_poll));
            }
            s.poll(now)?;
            f(s)
        })?;
        if let Some(value) = reply {
            if let Some(since) = waiting {
                let end = crate::clock_ffi::now();
                let elapsed = end.saturating_sub(since);
                link(|s| {
                    s.visit.pacing.blocked(elapsed);
                    s.visit.timing.blocked(elapsed);
                });
            }
            return Ok(value);
        }
        waiting.get_or_insert_with(crate::clock_ffi::now);
        previous_poll = now;
        if now.saturating_sub(start) >= TIMEOUT_MS {
            return Err(Failure::Timeout);
        }
        if now >= pump {
            pump = now + 4;
            lifecycle::world(input_ffi::window::process);
            // SDL's event watch can latch a close during the pump itself.
            // Let the window dispatch it and finish the recording. It is
            // not an Escape request to go back to the menu.
            if input_ffi::closing() {
                lifecycle::world(input_ffi::window::process);
            }
            // A held pause must never cancel an unrelated exchange.
            // A fresh Escape after a visible hitch can leave a stalled link.
            if now.saturating_sub(start) >= 300 {
                let escape = input_ffi::with(|d| d.bits(27) & 0x80 != 0);
                if escape && arm_cancel {
                    return Err(Failure::Cancelled);
                }
                arm_cancel |= !escape;
            }
        }
        idle()?;
        sdl_ffi::delay(1);
    }
}

fn dispatch(m: Item) -> Result<()> {
    wait(|s| {
        if s.peer.queue.full() {
            return Ok(None);
        }
        s.peer.queue.push(m)?;
        s.poll(sdl_ffi::ticks())?;
        Ok(Some(()))
    })
}

fn send(kind: Kind, index: u32, values: &[u32]) -> Result<()> {
    dispatch(Item::new(kind, link(|s| s.visit.number), index, values)?)
}

fn incoming() -> Result<Item> {
    wait(|s| {
        let Some(m) = s.peer.queue.pop() else {
            return Ok(None);
        };
        if m.kind == Kind::Cancel {
            return Err(Failure::Disconnected);
        }
        Ok(Some(m))
    })
}

fn receive<const N: usize>(kind: Kind, index: u32) -> Result<[u32; N]> {
    incoming()?.read(kind, link(|s| s.visit.number), index)
}

fn exchange<const N: usize>(kind: Kind, index: u32, values: [u32; N]) -> Result<[u32; N]> {
    send(kind, index, &values)?;
    receive(kind, index)
}

fn agree<const N: usize>(kind: Kind, index: u32, values: [u32; N]) -> Result<()> {
    let remote = exchange(kind, index, values)?;
    if remote != values {
        let i = remote
            .iter()
            .zip(values)
            .position(|(a, b)| *a != b)
            .unwrap();
        crate::log!(
            "lan difference kind={kind:?} at={index} field={i} local={} peer={}",
            values[i],
            remote[i]
        );
        Err(Failure::Mismatch(kind))
    } else {
        Ok(())
    }
}

fn authority<const N: usize>(kind: Kind, index: u32, values: [u32; N]) -> Result<[u32; N]> {
    if host() {
        send(kind, index, &values)?;
        Ok(values)
    } else {
        receive(kind, index)
    }
}
