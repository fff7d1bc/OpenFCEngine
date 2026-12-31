//! Keep selection, archive-open carry and final mission parameters separate.
//! The menu can open a file before committing gear. A retry reverses this
//! order and may preserve values from the results board.
use super::*;
use crate::{
    actors::SESSION,
    camera::Options,
    camera_ffi,
    lan::results::{Next, RoundEnd},
    menu::{VISIT_LEVEL, VISIT_PLAYERS},
    mission::loadout::{self, VISIT_OPTIONS},
    observation::{
        checkpoint::agreement,
        start::{CARRY, snapshot},
    },
    records::Records,
    session::visits::{End, PilotSetup},
    stock, stock_ffi,
};

fn camera(c: Options) -> u32 {
    u32::from_le_bytes([c.start, c.cycle, c.mission, c.last])
}

fn settings(name: &str, digest: &str, modified: bool) -> Result<PilotSetup> {
    let mut shared = [0; 65];
    if modified
        || visit::settings().is_some_and(|s| {
            !stock::archive(false, s.map, false)
                .is_some_and(|archive| archive.to_bytes().eq_ignore_ascii_case(name.as_bytes()))
        })
        || !stock::matches(name.as_bytes(), digest.as_bytes())
        || !stock_ffi::launch::identity(c"missions/GlblData", &mut shared)
        || !stock::matches(b"GlblData", &shared[..64])
    {
        return Err(Failure::Mismatch(Kind::Setup));
    }
    // Rules version, content digest and the two local camera choices. Never
    // transmit a profile. Remember Last uses this pilot's value at admission.
    let local = camera_ffi::preferences(|p| p.profile(0));
    let mut offer = [0; 19];
    offer[0] = u32::from(crate::lan::PROTOCOL);
    offer[1] = u32::from(host()) | member() << 1;
    let (words, _) = digest.as_bytes().as_chunks::<4>();
    for (out, &bytes) in offer[2..18].iter_mut().zip(words) {
        *out = u32::from_le_bytes(bytes);
    }
    offer[18] = camera(local);
    let response = exchange(Kind::Setup, 0, offer)?;
    if response[0] != offer[0] || response[1] != offer[1] ^ 3 || response[2..18] != offer[2..18] {
        return Err(Failure::Mismatch(Kind::Setup));
    }
    let [start, cycle, mission, last] = response[18].to_le_bytes();
    let remote = Options {
        start,
        cycle,
        mission,
        last,
    };
    if !local.valid() || !remote.valid() {
        return Err(Failure::Invalid);
    }
    let slot = member();
    let mut pair = [remote; 2];
    pair[slot as usize] = local;
    let carry = lifecycle::world(|r| {
        let session = r.u32(SESSION);
        if session == 0 {
            return Err(Failure::Unexpected);
        }
        Ok(CARRY.map(|word| r.u32(session + 4 * word)))
    })?;
    agree(Kind::Start, 0, agreement(carry))?;
    Ok(PilotSetup {
        focus: Some(slot),
        owner: Some(slot),
        cameras: Some(pair),
    })
}

pub(crate) fn archive(name: &str, digest: &str, modified: bool) -> Option<PilotSetup> {
    if !active() {
        let peer = invitation()?;
        let link = Link::new(peer).ok()?;
        change(|state| *state = Some(link));
    }
    let (id, seat, host) = link(|s| {
        s.visit = Visit {
            number: s.visit.number + 1,
            ..Visit::default()
        };
        (s.visit.number, s.peer.pilot, s.peer.host)
    });
    crate::log!(
        "lan open visit={id} seat={seat} host={} archive={name} straight_hold={}",
        u8::from(host),
        crate::lan::commands::STRAIGHT_HOLD
    );
    match settings(name, digest, modified) {
        Ok(setup) => Some(setup),
        Err(e) => {
            fail(e);
            Some(PilotSetup {
                focus: Some(seat),
                owner: Some(seat),
                cameras: None,
            })
        }
    }
}

pub(crate) fn begin(r: Records<'_>) -> bool {
    if !active() {
        if reserved() {
            visit::stopped(Failure::Unexpected);
            return false;
        }
        return true;
    }
    let s = r.u32(SESSION);
    if s == 0
        || r.u32(s + VISIT_PLAYERS) != 2
        || r.focused() != Some(member())
        || visit::settings().is_some_and(|settings| !settings.installed(r))
    {
        fail(Failure::Mismatch(Kind::Start));
        return false;
    }
    let progress = snapshot(r, false);
    let mut fields = [0; 18];
    // The local sound, video and control preferences in the last part
    // of the save have no place in this agreement.
    let (words, _) = progress[..28].as_chunks::<4>();
    for (out, &bytes) in fields.iter_mut().zip(words) {
        *out = u32::from_le_bytes(bytes);
    }
    fields[7] = progress[36].into();
    fields[8] = r.u32(s + VISIT_LEVEL);
    fields[9] = r.u32(s + VISIT_PLAYERS);
    fields[10..12].copy_from_slice(&VISIT_OPTIONS.map(|at| r.u32(s + at)));
    // Agreement uses the live order, three complete words per seat.
    fields[12..15].copy_from_slice(&loadout::weapons(r, s, 0));
    fields[15..18].copy_from_slice(&loadout::weapons(r, s, 1));
    agree(Kind::Start, 1, agreement(fields)).unwrap_or_else(fail);
    !failed()
}

pub(crate) fn seed(live: u32) -> u32 {
    if !active() {
        return live;
    }
    let n = link(|s| {
        s.visit.seeds += 1;
        s.visit.seeds
    });
    match authority(Kind::Seed, n, [live]) {
        Ok([1111]) if n == 1 => 1111,
        Ok([value]) if n == 2 && value <= i32::MAX as u32 => value,
        Ok(_) => {
            fail(Failure::Invalid);
            live
        }
        Err(e) => {
            fail(e);
            live
        }
    }
}

/// A host sends only completed, nonempty prefixes. The other reader
/// cannot deliver a partial prefix or expose the next script too early.
pub(crate) fn limit(ready: u32) -> u32 {
    let now = sdl_ffi::ticks();
    let service = link(|s| {
        let since = *s.visit.load_since.get_or_insert(now);
        if now.saturating_sub(since) >= TIMEOUT_MS {
            return Err(Failure::Timeout);
        }
        s.poll(now)
    });
    if let Err(e) = service {
        fail(e);
        return 0;
    }
    if ready == 0 {
        return 0;
    }
    let (index, mut want) = link(|s| (s.visit.batches, s.visit.wanted));
    if want == 0 {
        match authority(Kind::Batch, index, [ready]) {
            Ok([n @ 1..=4]) => {
                want = n;
                link(|s| s.visit.wanted = n);
            }
            Ok(_) => {
                fail(Failure::Invalid);
                return 0;
            }
            Err(e) => {
                fail(e);
                return 0;
            }
        }
    }
    if ready < want { 0 } else { want }
}

pub(crate) fn taken(count: u32) {
    if count == 0 || !active() {
        return;
    }
    if !link(|s| {
        s.visit.batches += 1;
        s.visit.load_since = None;
        core::mem::take(&mut s.visit.wanted) == count
    }) {
        fail(Failure::Mismatch(Kind::Batch));
    }
}

pub(crate) fn close(end: End) -> RoundEnd {
    let in_room = reserved();
    let Some((next, playing, error)) = change(|s| {
        let s = s.as_ref()?;
        // A direct link has no lobby. Both devices must have confirmed
        // the pause decision before we can carry a live room across it.
        let paused = in_room && s.visit.votes.status() == Pause::Decided(Vote::Lobby);
        let decision = s.visit.board.decision().or(paused.then_some(Next::Lobby));
        let next = Next::at_close(end, decision);
        Some((next, s.visit.playing, s.error))
    }) else {
        return RoundEnd::Local;
    };
    let cancelled = input_ffi::closing() || !playing;
    let closed = next.close(
        error.or(cancelled.then_some(Failure::Cancelled)),
        |word| agree(Kind::Closed, sample(), [word]),
        || wait(|s| Ok(s.peer.queue.flushed().then_some(()))),
    );
    if error.is_none()
        && let RoundEnd::Failed(reason) = closed
    {
        fail(reason);
    }
    // Both pilots agreed and our final message was acknowledged. Reply to
    // duplicates if the peer lost our ack, but it may already have left.
    if closed == RoundEnd::Agreed(Next::Leave) {
        let until = sdl_ffi::ticks() + 180;
        while !input_ffi::closing() && sdl_ffi::ticks() < until {
            if link(|s| s.poll(sdl_ffi::ticks())).is_err() {
                break;
            }
            sdl_ffi::delay(2);
        }
    }
    let (visit, n, blocks, error) = link(|s| {
        s.visit.timing.report(s.visit.number, s.peer.host);
        s.visit.controls.report(s.visit.number);
        (s.visit.number, s.visit.sample, s.visit.batches, s.error)
    });
    crate::log!(
        "lan close visit={visit} samples={n} batches={blocks} retry={} error={error:?}",
        u8::from(next == Next::Rematch)
    );
    if closed != RoundEnd::Agreed(Next::Rematch) {
        let finished = change(Option::take).expect("active LAN match");
        if in_room
            && !input_ffi::closing()
            && let Some(route) =
                closed.lobby(finished.peer.host, finished.visit.board.close_requested)
        {
            visit::park(finished.peer, route);
        }
    }
    closed
}
