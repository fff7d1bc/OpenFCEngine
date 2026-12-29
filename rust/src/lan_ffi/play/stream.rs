//! A guest command crosses the network once as a numbered proposal. The
//! host sends a turn with both accepted controls and the authoritative
//! clock. The guest runs every turn in order, even after a burst.
use super::*;
use crate::{
    lan::{
        commands::{Clock, Line, Turn, timing::InputTiming},
        pacing::{CaptureClock, SLACK},
    },
    mission::phase::{BOARD, PLAY},
};

// Allow up to 160 ms for a state response at normal play speed.
// Keep this below the command history so a slow guest can still submit
// fresh input while it works through the confirmed turns.
const CHECK_GRACE: u32 = 6;

#[derive(Default)]
pub(in crate::lan_ffi) struct Controls {
    // The guest stream is shared. The host can also collect local presses
    // while a transition or modifier requires a real guest answer.
    line: Line,
    local: Line,
    expected: Option<(u32, [u32; 12])>,
    cadence: CaptureClock,
    inputs: InputTiming,
    sealed_at: u32,
    coalesced: u32,
    carried: u32,
    neutral: u32,
    motion_cuts: u32,
    first_cut: u32,
    longest: u32,
    missing_at: u32,
    retired: u32,
    local_retired: u32,
    checks: u32,
    overdue: u32,
}

impl Controls {
    pub(super) fn sealed(&self, at: u32) -> bool {
        self.sealed_at == at
    }

    pub(in crate::lan_ffi) fn host_overdue(&self, at: u32) -> bool {
        !self.sealed(at) && self.local.can_sample() && self.cadence.overdue(crate::clock_ffi::now())
    }

    // On resuming the menu clock accounts for the current tick. The next
    // input belongs to the next tick. Do not sample the closing menu key.
    pub(super) fn resume(&mut self, now: u64) {
        self.cadence.advance(now);
    }

    pub(in crate::lan_ffi) fn report(&self, visit: u32) {
        crate::log!(
            "lan delivery visit={visit} through={} coalesced={} carried={} neutral={} \
             missing_max={} retired={} checks={} host_retired={} check_waits={} \
             missing_at={} motion_cuts={} first_cut={}",
            self.line.through,
            self.coalesced,
            self.carried,
            self.neutral,
            self.longest,
            self.retired,
            self.checks,
            self.local_retired,
            self.overdue,
            self.missing_at,
            self.motion_cuts,
            self.first_cut
        );
        self.inputs.report(visit);
    }

    fn count(&mut self, before: u32, turn: Turn, sample: u32) {
        let used = turn.through - before;
        if used != 0 {
            self.coalesced += used - 1;
        } else if turn.guest == 0 {
            self.neutral += 1;
            if self.line.motion_cut() {
                if self.motion_cuts == 0 {
                    self.first_cut = sample;
                }
                self.motion_cuts += 1;
            }
        } else {
            self.carried += 1;
        }
        if self.line.missing > self.longest {
            self.longest = self.line.missing;
            self.missing_at = sample - self.longest + 1;
        }
    }
}

fn next(s: &mut Link) -> Result<Option<Item>> {
    let v = &mut s.visit;
    while let Some(item) = s.peer.queue.pop() {
        match item.kind {
            Kind::Cancel => return Err(Failure::Disconnected),
            Kind::State => {
                let (at, local) = v.controls.expected.take().ok_or(Failure::Unexpected)?;
                let peer = item.read(Kind::State, v.number, at)?;
                if peer != local {
                    difference(at, local, peer);
                    return Err(Failure::Mismatch(Kind::State));
                }
                v.controls.checks += 1;
            }
            _ => return Ok(Some(item)),
        }
    }
    Ok(None)
}

// Checkpoints have their own place in the reliable stream. Waiting on every
// 32nd sample would turn a slow link into a regular hitch. A peer may not
// build up a second unchecked interval.
pub(super) fn check(r: Records<'_>) -> Result<()> {
    let state = checkpoint::read(r);
    let at = sample();
    link(|s| {
        if s.visit.controls.expected.replace((at, state)).is_some() {
            return Err(Failure::Unexpected);
        }
        Ok(())
    })?;
    send(Kind::State, at, &state)
}

fn read_local(r: Records<'_>) -> u32 {
    input_ffi::window::process(r);
    if r.u32(PHASE) == PLAY {
        return input_ffi::session::local_word(r);
    }
    let visit = input_ffi::sample_players(r);
    input_ffi::session::collect(r, visit);
    if r.u32(PHASE) == BOARD && reserved() {
        link(|s| s.visit.board.buttons())
    } else {
        r.u32(BUTTONS + 4 * member())
    }
}

// The guest follows a monotonic device clock. The host samples before
// each turn, during a wait and when a late reply would leave a hole
// between those two pumps. Recheck room before consuming a physical edge.
// Results always publish one vote.
fn capture(r: Records<'_>, hosting: bool) -> Result<()> {
    let now = crate::clock_ffi::now();
    let playing = r.u32(PHASE) == PLAY;
    if playing
        && !link(|s| {
            let c = &s.visit.controls;
            if hosting {
                c.local.can_sample() && (!c.local.queued() || c.cadence.due(now))
            } else {
                c.cadence.due(now) && c.line.can_sample() && !s.peer.queue.full()
            }
        })
    {
        return Ok(());
    }
    let word = read_local(r);
    let proposal = link(|s| {
        let v = &mut s.visit;
        let c = &mut v.controls;
        if playing {
            c.cadence.advance(now);
        }
        if hosting {
            c.local.push(word)?;
            c.inputs.sampled(&c.local, now);
            Ok(None)
        } else {
            let item = c.line.propose(v.number, v.phase, word)?;
            c.inputs.sampled(&c.line, now);
            Ok(Some(item))
        }
    })?;
    if let Some(item) = proposal {
        dispatch(item)?;
    }
    Ok(())
}

pub(in crate::lan_ffi) fn read_overdue_host(r: Records<'_>) -> Result<()> {
    if r.u32(PHASE) == PLAY {
        capture(r, true)?;
    }
    Ok(())
}

// An already queued turn can release the last slot without ever entering
// the wait loop. Give a due read that slot before the next expensive draw.
pub(super) fn refill(r: Records<'_>) -> Result<()> {
    capture(r, false)
}

pub(super) fn guest_turn(r: Records<'_>, playing: bool) -> Result<Turn> {
    capture(r, false)?;
    service(
        |s| {
            let Some(item) = next(s)? else {
                return Ok(None);
            };
            let v = &mut s.visit;
            let controls = &mut v.controls;
            let before = controls.line.through;
            let turn = controls
                .line
                .accept(&item, v.number, v.sample, v.phase, playing)?;
            controls.count(before, turn, v.sample);
            controls
                .inputs
                .accepted(&controls.line, v.sample, crate::clock_ffi::now());
            Ok(Some(turn))
        },
        || if playing { capture(r, false) } else { Ok(()) },
    )
}

// Drain all available guest commands at once. Do not spend one whole
// simulation step per stale copy of a held button.
fn offers(s: &mut Link) -> Result<Option<Item>> {
    while let Some(item) = next(s)? {
        if item.kind != Kind::Actions {
            return Ok(Some(item));
        }
        let v = &mut s.visit;
        v.controls.line.receive(&item, v.number, v.phase)?;
    }
    Ok(None)
}

pub(super) fn host_turn(r: Records<'_>, playing: bool) -> Result<Turn> {
    capture(r, true)?;
    let clock: Clock = [r.u32(CLOCK), r.u32(REAL_CLOCK), r.u32(DELTA)];
    // Give an already travelling command a little scheduling slack. Once
    // we have missed, keep playing without paying the slack on every tick.
    let deadline = crate::clock_ffi::now() + SLACK;
    let mut waited_for_check = false;
    service(
        |s| {
            if offers(s)?.is_some() {
                return Err(Failure::Unexpected);
            }
            let v = &s.visit;
            let line = &v.controls.line;
            let overdue = v
                .controls
                .expected
                .is_some_and(|(at, _)| v.sample - at >= CHECK_GRACE);
            waited_for_check |= overdue;
            let slack = line.missing == 0 && crate::clock_ffi::now() < deadline;
            let required = !playing || line.must_wait() || slack;
            Ok((!overdue && (!required || line.queued())).then_some(()))
        },
        || if playing { capture(r, true) } else { Ok(()) },
    )?;
    let (turn, packet) = link(|s| {
        let v = &mut s.visit;
        let controls = &mut v.controls;
        let before = controls.line.through;
        if waited_for_check {
            controls.overdue += 1;
        }
        // A slightly slower guest can arrive a fraction later each tick.
        // Start the next interval from a real arrival. A missed deadline
        // alone must never stretch host time during a burst of lost packets.
        if playing && (controls.line.queued() || waited_for_check) {
            v.pacing.admit_pair();
        }
        let host = controls.local.take_local()?;
        let turn = controls.line.decide(host, clock, playing)?;
        controls.count(before, turn, v.sample);
        controls
            .inputs
            .accepted(&controls.local, v.sample, crate::clock_ffi::now());
        let packet = turn.packet(v.number, v.sample, v.phase, controls.line.epoch)?;
        Ok((turn, packet))
    })?;
    dispatch(packet)?;
    Ok(turn)
}

// The guest first seals the stream behind any commands captured while
// waiting. The host can then acknowledge both the last command received
// and the last one used. Nothing may pass into the next control epoch.
pub(in crate::lan_ffi) fn boundary(r: Records<'_>) -> Result<()> {
    let hosting = host();
    let at = sample();
    let state = checkpoint::read(r);
    let emit = || {
        let mut words = [0; 16];
        words[..4].copy_from_slice(&link(|s| s.visit.controls.line.boundary(s.visit.phase)));
        words[4..].copy_from_slice(&state);
        send(Kind::Boundary, at, &words)
    };
    if !hosting {
        emit()?;
    }
    let item = wait(if hosting { offers } else { next })?;
    let remote: [u32; 16] = item.read(Kind::Boundary, link(|s| s.visit.number), at)?;
    if remote[4..] != state {
        difference(at, state, remote[4..].try_into().unwrap());
        return Err(Failure::Mismatch(Kind::State));
    }
    let cut = remote[..4].try_into().unwrap();
    if !link(|s| {
        let v = &s.visit;
        v.controls.expected.is_none() && v.controls.line.boundary(v.phase) == cut
    }) {
        return Err(Failure::Mismatch(Kind::Boundary));
    }
    if hosting {
        emit()?;
    }
    link(|s| {
        let v = &mut s.visit;
        let controls = &mut v.controls;
        controls.retired += controls.line.retire(v.phase, cut)?;
        if hosting {
            controls.local_retired += controls.local.discard()?;
        }
        controls.cadence = CaptureClock::default();
        controls.sealed_at = at;
        Ok(())
    })
}
