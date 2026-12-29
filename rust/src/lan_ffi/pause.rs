//! Either player can end a match. Both must agree before it resumes.
//! Player thinking time is unbounded while both panels are servicing the link.
use super::*;

#[derive(Clone, Copy, PartialEq, Eq)]
pub(crate) enum Pause {
    Waiting,
    PartnerReady,
    Decided(bool),
}

#[derive(Default)]
pub(super) struct Votes {
    sent: Option<bool>,
    received: Option<bool>,
}

impl Votes {
    pub(super) fn status(&self) -> Pause {
        match (self.sent, self.received) {
            (Some(a), Some(b)) => Pause::Decided(a || b),
            (_, Some(false)) => Pause::PartnerReady,
            _ => Pause::Waiting,
        }
    }
}

pub(crate) fn prepare_pause(r: crate::records::Records<'_>) {
    if !active() {
        return;
    }
    link(|s| {
        s.visit.pacing.finish(crate::clock_ffi::now());
        s.visit.timing.interrupt();
        s.visit.votes = Votes::default();
    });
    play::boundary(r).unwrap_or_else(fail);
}

pub(crate) fn cancel() {
    if active() {
        fail(Failure::Cancelled);
    }
}

fn update(s: &mut Link, action: Option<bool>) -> Result<Pause> {
    let now = sdl_ffi::ticks();
    s.poll(now)?;
    let v = &mut s.visit;
    if v.votes.received.is_none()
        && let Some(message) = s.peer.queue.pop()
    {
        if message.kind == Kind::Cancel {
            return Err(Failure::Disconnected);
        }
        let [answer] = message.read(Kind::Decision, v.number, v.sample)?;
        if answer > 1 {
            return Err(Failure::Invalid);
        }
        v.votes.received = Some(answer == 1);
    }
    if v.votes.sent.is_none()
        && v.votes.received == Some(false)
        && let Some(next) = s.peer.queue.pop()
    {
        return Err(if next.kind == Kind::Cancel {
            Failure::Disconnected
        } else {
            Failure::Unexpected
        });
    }
    if v.votes.sent.is_none() {
        // Reply even if a note editor is still open when the other side leaves.
        let response = if v.votes.received == Some(true) {
            Some(true)
        } else {
            action
        };
        if let Some(leave) = response {
            s.peer.queue.push(Item::new(
                Kind::Decision,
                v.number,
                v.sample,
                &[u32::from(leave)],
            )?)?;
            v.votes.sent = Some(leave);
            s.flush(now, &mut [0; MAX_PACKET])?;
        }
    }
    if now.saturating_sub(s.heard) >= TIMEOUT_MS {
        return Err(Failure::Timeout);
    }
    Ok(s.visit.votes.status())
}

pub(crate) fn vote(action: Option<bool>) -> Pause {
    match link(|s| update(s, action)) {
        Ok(status) => status,
        Err(reason) => {
            fail(reason);
            Pause::Decided(true)
        }
    }
}

/// Keep the current frame during a quick acknowledgement. A slow peer
/// still gets the normal waiting panel, including the manual exit.
pub(crate) fn submit_vote(leave: bool) -> Pause {
    let mut result = vote(Some(leave));
    let start = sdl_ffi::ticks();
    while !matches!(result, Pause::Decided(_)) && !input_ffi::closing() {
        let elapsed = sdl_ffi::ticks().saturating_sub(start);
        if elapsed >= 200 {
            break;
        }
        sdl_ffi::delay(4);
        lifecycle::world(input_ffi::window::process);
        result = vote(None);
    }
    result
}

/// A scripted panel may have returned without polling. Both paths finish
/// the same single exchange, even when both pilots open Pause together.
pub(crate) fn decision(leave: bool) -> bool {
    if !active() {
        return leave;
    }
    let final_vote = wait(|s| match update(s, Some(leave))? {
        Pause::Decided(result) => Ok(Some(result)),
        _ => Ok(None),
    });
    final_vote.unwrap_or_else(|e| {
        fail(e);
        true
    })
}
