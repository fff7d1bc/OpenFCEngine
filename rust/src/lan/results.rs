//! Either pilot may leave or return to setup. A rematch needs two pilots.
//! An offer to play again stays reversible until both agree. A final message
//! from each side resolves a late change of mind without starting a split round.
use super::{Failure, Result};
use crate::{input::Actions, session::visits::End};

#[derive(Clone, Copy, PartialEq, Eq, Debug, PartialOrd, Ord)]
pub enum Next {
    Rematch,
    Lobby,
    Leave,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum RoundEnd {
    Local,
    Agreed(Next),
    Failed(Failure),
}

/// Closing a match and closing its room are separate choices. Only a
/// joint return can reuse the guest's endpoint and outstanding messages.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(crate) enum LobbyReturn {
    Together,
    Waiting,
}

impl RoundEnd {
    pub fn allows_retry(self) -> bool {
        matches!(self, Self::Local | Self::Agreed(Next::Rematch))
    }

    pub(crate) fn lobby(self, host: bool, close_requested: bool) -> Option<LobbyReturn> {
        if close_requested {
            return None;
        }
        match self {
            Self::Agreed(Next::Lobby) => Some(LobbyReturn::Together),
            Self::Agreed(Next::Leave)
            | Self::Failed(Failure::Disconnected | Failure::Timeout | Failure::Cancelled)
                if host =>
            {
                Some(LobbyReturn::Waiting)
            }
            _ => None,
        }
    }
}

impl Next {
    /// Only the mission can commit a retry. The lobby destination can
    /// come from the results board or a shared pause decision.
    pub fn at_close(end: End, decision: Option<Self>) -> Self {
        match end {
            End::Retry => Self::Rematch,
            End::Finish(_) if decision == Some(Self::Lobby) => Self::Lobby,
            End::Finish(_) => Self::Leave,
        }
    }

    /// Closed words differ from board votes. A continuing connection
    /// carries its acknowledgements into the next round or the lobby.
    pub fn close(
        self,
        error: Option<Failure>,
        agree: impl FnOnce(u32) -> Result<()>,
        drain: impl FnOnce() -> Result<()>,
    ) -> RoundEnd {
        if let Some(reason) = error {
            return RoundEnd::Failed(reason);
        }
        let word = match self {
            Self::Rematch => 1,
            Self::Lobby => 2,
            Self::Leave => 0,
        };
        if let Err(e) = agree(word) {
            return RoundEnd::Failed(e);
        }
        if self == Self::Leave
            && let Err(e) = drain()
        {
            return RoundEnd::Failed(e);
        }
        RoundEnd::Agreed(self)
    }

    /// Both peers publish this command once. A recording carries their
    /// decision and can finish without opening a network connection.
    pub fn buttons(self) -> u32 {
        if self == Self::Rematch {
            Actions::MAP
        } else {
            Actions::CAMERA
        }
    }
}

#[derive(Default)]
pub struct Ballot {
    offered: bool,
    peer_offered: bool,
    sent: Option<Next>,
    received: Option<Next>,
}

const OFFER: u32 = 0;
const ACCEPT: u32 = 1;
const LOBBY: u32 = 2;
const LEAVE: u32 = 3;

impl Ballot {
    pub fn offered(&self) -> bool {
        self.offered
    }
    pub fn peer_offered(&self) -> bool {
        self.peer_offered
    }
    pub fn locked(&self) -> bool {
        self.sent.is_some()
    }

    pub fn receive(&mut self, word: u32) -> Result<()> {
        if self.received.is_some() {
            return Err(Failure::Unexpected);
        }
        match word {
            OFFER if !self.peer_offered => self.peer_offered = true,
            ACCEPT if self.offered && self.peer_offered => self.received = Some(Next::Rematch),
            LOBBY => self.received = Some(Next::Lobby),
            LEAVE => self.received = Some(Next::Leave),
            _ => return Err(Failure::Invalid),
        }
        Ok(())
    }

    /// The caller drains this before waiting. A second pilot accepting a
    /// rematch sends the offer and the final acknowledgement in order.
    pub fn send(&mut self, choice: Option<Next>) -> Option<u32> {
        if self.locked() {
            return None;
        }
        let decision = match choice.max(self.received) {
            Some(Next::Leave) => (Next::Leave, LEAVE),
            Some(Next::Lobby) => (Next::Lobby, LOBBY),
            Some(Next::Rematch) if !self.offered => {
                self.offered = true;
                return Some(OFFER);
            }
            _ if self.offered && self.peer_offered => (Next::Rematch, ACCEPT),
            _ => return None,
        };
        self.sent = Some(decision.0);
        Some(decision.1)
    }

    pub fn outcome(&self) -> Option<Next> {
        Some(self.sent?.max(self.received?))
    }
}

#[cfg(test)]
mod tests {
    use super::{Next::*, *};
    use alloc::vec::Vec;

    #[test]
    fn the_host_can_keep_a_room_without_keeping_its_previous_guest() {
        use RoundEnd::{Agreed, Failed, Local};
        for end in [
            Agreed(Leave),
            Failed(Failure::Disconnected),
            Failed(Failure::Timeout),
            Failed(Failure::Cancelled),
        ] {
            assert_eq!(end.lobby(true, false), Some(LobbyReturn::Waiting));
            assert_eq!(end.lobby(false, false), None);
            assert_eq!(end.lobby(true, true), None);
        }
        for host in [true, false] {
            assert_eq!(
                Agreed(Lobby).lobby(host, false),
                Some(LobbyReturn::Together)
            );
            for end in [
                Local,
                Agreed(Rematch),
                Failed(Failure::Mismatch(crate::lan::Kind::State)),
                Failed(Failure::Socket),
            ] {
                assert_eq!(end.lobby(host, false), None);
            }
        }
    }

    #[test]
    fn closed_words_and_retry_follow_the_committed_mission() {
        let finished = End::Finish(c"pa-win");
        assert!(RoundEnd::Local.allows_retry());
        for (end, board, route, word) in [
            (End::Retry, Some(Rematch), Rematch, 1),
            (End::Retry, None, Rematch, 1),
            (End::Retry, Some(Lobby), Rematch, 1),
            (finished, Some(Lobby), Lobby, 2),
            (finished, Some(Leave), Leave, 0),
            (finished, Some(Rematch), Leave, 0),
            (End::Finish(c"leave"), Some(Lobby), Lobby, 2),
            (End::Finish(c"leave"), None, Leave, 0),
        ] {
            let mut sent = None;
            let mut drained = false;
            let closed = Next::at_close(end, board).close(
                None,
                |value| {
                    sent = Some(value);
                    Ok(())
                },
                || {
                    drained = true;
                    Ok(())
                },
            );
            assert_eq!(sent, Some(word));
            assert_eq!(drained, route == Leave);
            assert_eq!(closed, RoundEnd::Agreed(route));
            assert_eq!(closed.allows_retry(), route == Rematch);
        }
    }

    #[test]
    fn a_failed_exchange_never_reuses_the_peer() {
        let disconnected = Failure::Disconnected;
        let closed = Rematch.close(Some(disconnected), |_| unreachable!(), || unreachable!());
        assert_eq!(closed, RoundEnd::Failed(disconnected));
        assert_eq!(closed.lobby(true, false), Some(LobbyReturn::Waiting));
        for route in [Rematch, Lobby, Leave] {
            let mismatch = Failure::Mismatch(crate::lan::Kind::Closed);
            let closed = route.close(None, |_| Err(mismatch), || unreachable!());
            assert_eq!(closed, RoundEnd::Failed(mismatch));
            assert!(!closed.allows_retry());
            assert_eq!(closed.lobby(true, false), None);
        }
        // Agreement alone is insufficient when the peer will be dropped.
        let closed = Leave.close(None, |_| Ok(()), || Err(Failure::Timeout));
        assert_eq!(closed, RoundEnd::Failed(Failure::Timeout));
        assert_eq!(closed.lobby(true, true), None);
    }

    fn emit(b: &mut Ballot, choice: Option<Next>) -> Vec<u32> {
        let mut v = Vec::new();
        while let Some(word) = b.send(choice) {
            v.push(word);
        }
        v
    }

    #[test]
    fn concurrent_choices_agree_in_either_order() {
        for left in [Rematch, Lobby, Leave] {
            for right in [Rematch, Lobby, Leave] {
                let (mut a, mut b) = (Ballot::default(), Ballot::default());
                let x = emit(&mut a, Some(left));
                let y = emit(&mut b, Some(right));
                for word in x {
                    b.receive(word).unwrap();
                }
                for word in y {
                    a.receive(word).unwrap();
                }
                for word in emit(&mut a, None) {
                    b.receive(word).unwrap();
                }
                for word in emit(&mut b, None) {
                    a.receive(word).unwrap();
                }
                assert_eq!(a.outcome(), Some(left.max(right)));
                assert_eq!(b.outcome(), a.outcome());
            }
        }
        assert_eq!(Rematch.buttons(), Actions::MAP);
        assert_eq!(Lobby.buttons(), Actions::CAMERA);
        assert_eq!(Leave.buttons(), Actions::CAMERA);
    }

    #[test]
    fn late_accept_cannot_override_a_return_to_the_lobby() {
        let (mut a, mut b) = (Ballot::default(), Ballot::default());
        assert!(b.receive(ACCEPT).is_err());
        b.receive(a.send(Some(Rematch)).unwrap()).unwrap();
        assert!(b.peer_offered() && a.offered());
        assert_eq!(b.send(None), None);
        let answers = emit(&mut b, Some(Rematch));
        b.receive(a.send(Some(Lobby)).unwrap()).unwrap();
        assert_eq!(b.outcome(), Some(Lobby));
        for word in answers {
            a.receive(word).unwrap();
        }
        assert_eq!(a.outcome(), Some(Lobby));
        assert!(a.receive(LEAVE).is_err());
    }
}
