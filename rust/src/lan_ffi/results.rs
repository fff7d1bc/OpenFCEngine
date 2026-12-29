//! The board still draws and records its original statistics. Stop between
//! samples for the LAN decision. The recorder sees just the agreed exit key.
use super::*;
use crate::{
    dialogs::{Dialog, Page},
    lan::results::{Ballot, Next},
    mission::phase::{BOARD, PHASE},
    panel_ffi::{Updating, try_modal_live},
    records::Records,
};

#[derive(Default)]
pub(super) struct Board {
    neutral: u8,
    decision: Option<Next>,
    pub(super) close_requested: bool,
    sent: bool,
}

impl Board {
    pub fn decision(&self) -> Option<Next> {
        self.decision
    }
    pub fn buttons(&mut self) -> u32 {
        let Some(next) = self.decision else {
            return 0;
        };
        if self.sent {
            return 0;
        }
        self.sent = true;
        next.buttons()
    }
}

#[derive(Default)]
struct Footer {
    hosting: bool,
    ballot: Ballot,
    result: Option<Result<Next>>,
}

impl Footer {
    fn poll(&mut self, choice: Option<Next>) -> Result<Option<Next>> {
        let now = sdl_ffi::ticks();
        link(|s| {
            s.poll(now)?;
            if now.saturating_sub(s.heard) >= TIMEOUT_MS {
                return Err(Failure::Timeout);
            }
            let v = &s.visit;
            while self.ballot.outcome().is_none() {
                if let Some(word) = self.ballot.send(choice) {
                    s.peer
                        .queue
                        .push(Item::new(Kind::Board, v.number, v.sample, &[word])?)?;
                    continue;
                }
                let Some(item) = s.peer.queue.pop() else {
                    break;
                };
                if item.kind == Kind::Cancel {
                    return Err(Failure::Disconnected);
                }
                let [word] = item.read(Kind::Board, v.number, v.sample)?;
                self.ballot.receive(word)?;
            }
            s.flush(now, &mut [0; MAX_PACKET])?;
            Ok(self.ballot.outcome())
        })
    }

    fn choose(mut self) -> Result<Next> {
        let mut focus = 0;
        loop {
            let hit = try_modal_live(&mut self, &mut focus);
            if input_ffi::closing() {
                return Err(Failure::Cancelled);
            }
            if let Some(done) = self.result {
                return done;
            }
            let choice = match hit {
                Some(0) => Next::Rematch,
                Some(1 | -1) => Next::Lobby,
                Some(2) => {
                    // The ballot echoes a peer's Leave. Only this local
                    // selection asks the host to stop listening.
                    link(|s| s.visit.board.close_requested = true);
                    Next::Leave
                }
                Some(_) => continue,
                None => return Err(Failure::Cancelled),
            };
            if let Some(done) = self.poll(Some(choice))? {
                return Ok(done);
            }
            // Avoid flashing a waiting banner during a normal round trip.
            let since = sdl_ffi::ticks();
            while self.ballot.locked() && sdl_ffi::ticks().saturating_sub(since) < 150 {
                sdl_ffi::delay(3);
                lifecycle::world(input_ffi::window::process);
                if input_ffi::closing() {
                    return Err(Failure::Cancelled);
                }
                if let Some(done) = self.poll(None)? {
                    return Ok(done);
                }
            }
        }
    }
}

impl Updating for Footer {
    fn refresh(&mut self) -> i32 {
        let before = self.ballot.peer_offered();
        self.result = self.poll(None).transpose();
        if self.result.is_some() {
            -1
        } else {
            i32::from(before != self.ballot.peer_offered())
        }
    }
    fn view(&self) -> Dialog<'_> {
        let mut d = Dialog {
            title: b"LAN RESULTS",
            page: Page::Results,
            rows: 3,
            inactive: if self.ballot.locked() { 0b111 } else { 0 },
            body: if self.ballot.locked() {
                b"CONFIRMING WITH THE OTHER PILOT..."
            } else if self.ballot.offered() {
                b"REMATCH REQUESTED. WAITING FOR THE OTHER PILOT."
            } else if self.ballot.peer_offered() {
                b"THE OTHER PILOT WANTS A REMATCH."
            } else {
                b"REMATCH REQUIRES BOTH PILOTS. BACK RETURNS TO LOBBY."
            },
            ..Dialog::default()
        };
        let leave: &[u8] = if self.hosting {
            b"CLOSE LOBBY"
        } else {
            b"LEAVE LOBBY"
        };
        d.labels[..3].copy_from_slice(&[b"REMATCH", b"RETURN TO LOBBY", leave]);
        d
    }
}

pub(super) fn presented(r: Records<'_>) {
    if r.u32(PHASE) != BOARD || !reserved() || failed() {
        return;
    }
    let show = link(|s| {
        let v = &mut s.visit;
        if v.phase != BOARD || v.board.decision.is_some() {
            return false;
        }
        // Show the board and clear the last combat sample before voting.
        v.board.neutral += 1;
        v.board.neutral == 2
    });
    if !show {
        return;
    }
    if let Err(e) = play::boundary(r) {
        return fail(e);
    }
    link(|s| s.visit.timing.interrupt());
    let start = crate::clock_ffi::now();
    let result = Footer {
        hosting: host(),
        ..Footer::default()
    }
    .choose();
    let elapsed = crate::clock_ffi::now().saturating_sub(start);
    crate::session_ffi::fc_timing_break();
    if input_ffi::closing() {
        lifecycle::world(input_ffi::window::process);
        if !active() {
            return;
        }
    }
    match result {
        Err(e) => fail(e),
        Ok(next) => {
            link(|s| {
                s.visit.pacing.blocked(elapsed);
                s.visit.board.decision = Some(next);
            });
            crate::log!("lan results sample={} choice={next:?}", sample());
        }
    }
}
