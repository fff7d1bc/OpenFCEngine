//! A sample can pan a map or answer the results board without moving
//! the world. The play clock is sampled before device bindings. The
//! action pair is committed immediately before the recorder sees it.
use super::*;
use crate::{
    actors::{CLOCK, DELTA, PLAYER_COUNT},
    clock_ffi::Timeline,
    input::keyboard::BUTTONS,
    mission::{
        flow::frame::{REAL_CLOCK, SERIAL},
        phase::PHASE,
    },
    observation::checkpoint,
    records::Records,
};

fn compare(r: Records<'_>, kind: Kind) -> Result<()> {
    let at = sample();
    let local = checkpoint::read(r);
    let remote = exchange(kind, at, local)?;
    if remote != local {
        difference(at, local, remote);
        return Err(Failure::Mismatch(kind));
    }
    Ok(())
}

fn difference(at: u32, local: [u32; 12], remote: [u32; 12]) {
    let i = remote.iter().zip(local).position(|(a, b)| *a != b).unwrap();
    let group = ["visit", "pilot1", "pilot2", "roster", "rules", "random"][i / 2];
    crate::log!(
        "lan state difference at={at} group={group} local={} peer={}",
        local[i],
        remote[i]
    );
}

pub(crate) fn ready(r: Records<'_>) -> bool {
    if !active() {
        return true;
    }
    if r.u32(PLAYER_COUNT) != 2
        || !link(|s| s.visit.seeds == 2 && s.visit.wanted == 0 && s.visit.batches > 0)
    {
        fail(Failure::Mismatch(Kind::Ready));
        return false;
    }
    compare(r, Kind::Ready).unwrap_or_else(fail);
    if failed() {
        return false;
    }
    link(|s| s.visit.playing = true);
    crate::log!(
        "lan ready visit={} seat={}",
        link(|s| s.visit.number),
        member()
    );
    true
}

mod stream;
pub(super) use stream::{Controls, boundary, read_overdue_host};

pub(crate) fn step(r: Records<'_>, time: &mut Timeline) {
    publish(r, time).unwrap_or_else(fail);
    link(|s| s.visit.timing.inputs_ready());
}

fn publish(r: Records<'_>, time: &mut Timeline) -> Result<()> {
    let phase = r.u32(PHASE);
    let hosting = host();
    if hosting {
        time.measure(r);
    }
    link(|s| {
        let v = &mut s.visit;
        v.sample = v.sample.checked_add(1).ok_or(Failure::Unexpected)?;
        v.phase = phase;
        if v.sample != r.u32(SERIAL) {
            return Err(Failure::Unexpected);
        }
        let now = crate::clock_ffi::now();
        if hosting {
            v.pacing.begin(now);
        }
        v.timing.begin(v.sample, phase, now);
        Ok(())
    })?;
    let playing = phase == crate::mission::phase::PLAY;
    if playing {
        lifecycle::network_sample();
    }
    let turn = if hosting {
        stream::host_turn(r, playing)?
    } else {
        let turn = stream::guest_turn(r, playing)?;
        let [play, real, delta] = turn.clock;
        r.set_u32(CLOCK, play);
        r.set_u32(REAL_CLOCK, real);
        r.set_u32(DELTA, delta);
        turn
    };
    let mut words = turn.pair(member() ^ u32::from(!hosting))?;
    // The board reads the previous actions before polling new buttons.
    // A held camera or map on the final countdown tick is not a vote.
    use crate::{
        input::Actions,
        mission::phase::{COUNTDOWN, FROZEN, PLAY},
    };
    if r.u32(PHASE) == PLAY
        && r.u32(COUNTDOWN) > 0
        && r.u32(COUNTDOWN) <= r.u32(DELTA)
        && r.u8(FROZEN) == 0
        && reserved()
    {
        for word in &mut words {
            *word &= !(Actions::MAP | Actions::CAMERA);
        }
    }
    let [first, second] = words;
    r.set_u32(BUTTONS, first);
    r.set_u32(BUTTONS + 4, second);
    if playing && !hosting && (first | second) & crate::input::published::ESCAPE == 0 {
        stream::refill(r)?;
    }
    Ok(())
}

fn sync(kind: Kind, value: u32) -> u32 {
    if !active() {
        return value;
    }
    match authority(kind, sample(), [value]) {
        Ok([agreed]) => agreed,
        Err(e) => {
            fail(e);
            value
        }
    }
}
pub(crate) fn map_clock(live: u32) -> u32 {
    sync(Kind::Map, live)
}
pub(crate) fn menu_clock(live: u32) -> u32 {
    // The local close key has already been consumed. Time spent waiting
    // for the host also counts toward the next device sample.
    let closed = active().then(crate::clock_ffi::now);
    let clock = sync(Kind::Resume, live);
    if let Some(at) = closed
        && !failed()
        && !host()
    {
        link(|s| s.visit.controls.resume(at));
    }
    clock
}

pub(crate) fn pass(r: Records<'_>) {
    if !active() || failed() {
        return;
    }
    link(|s| {
        let now = crate::clock_ffi::now();
        s.visit.pacing.finish(now);
        s.visit.timing.finish(now);
    });
    // A pause already retired every queued command on this turn.
    if !link(|s| s.visit.controls.sealed(s.visit.sample)) {
        if r.u32(PHASE) != link(|s| s.visit.phase) {
            boundary(r).unwrap_or_else(fail);
        } else if sample().is_multiple_of(32) {
            stream::check(r).unwrap_or_else(fail);
        }
    }
    results::presented(r);
}

pub(crate) fn finish(r: Records<'_>) {
    if active() && !failed() && link(|s| s.visit.playing) {
        // pass seals the last turn. The outro has no device samples,
        // but the resulting world still needs a final comparison.
        if !link(|s| s.visit.controls.sealed(s.visit.sample)) {
            return fail(Failure::Unexpected);
        }
        compare(r, Kind::Result).unwrap_or_else(fail);
    }
}
