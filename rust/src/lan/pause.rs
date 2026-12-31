//! Both pilots must choose Resume. Either can request the lobby, but the
//! decision is final only when each side has committed one reply.
use super::{Failure, Item, Kind, Result, queue::Queue};
use Vote::{Lobby, Resume};

/// Wire values for a pause decision. Ending the link uses Cancel instead.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(crate) enum Vote {
    Resume = 0,
    Lobby = 1,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(crate) enum Pause {
    Waiting,
    PartnerReady,
    Decided(Vote),
    Failed,
}

impl Pause {
    /// A failed link closes the mission without agreeing to share a lobby.
    pub(crate) fn leave_mission(self) -> Option<bool> {
        match self {
            Self::Waiting | Self::PartnerReady => None,
            Self::Decided(Resume) => Some(false),
            Self::Decided(Lobby) | Self::Failed => Some(true),
        }
    }
}

#[derive(Default)]
pub(crate) struct Votes {
    sent: Option<Vote>,
    received: Option<Vote>,
}

impl Votes {
    pub(crate) fn status(&self) -> Pause {
        match (self.sent, self.received) {
            (Some(Resume), Some(Resume)) => Pause::Decided(Resume),
            (Some(_), Some(_)) => Pause::Decided(Lobby),
            (None, Some(Resume)) => Pause::PartnerReady,
            _ => Pause::Waiting,
        }
    }

    /// Consume only this pause's decision. Return true when a new reply
    /// was queued so the caller can flush it immediately.
    pub(crate) fn exchange(
        &mut self,
        queue: &mut Queue,
        visit: u32,
        sample: u32,
        action: Option<Vote>,
    ) -> Result<bool> {
        if self.received.is_none()
            && let Some(message) = queue.pop()
        {
            if message.kind == Kind::Cancel {
                return Err(Failure::Disconnected);
            }
            let [answer] = message.read(Kind::Decision, visit, sample)?;
            self.received = Some(match answer {
                0 => Resume,
                1 => Lobby,
                _ => return Err(Failure::Invalid),
            });
        }
        if self.sent.is_some() {
            return Ok(false);
        }
        // A ready peer cannot advance while our panel is still open.
        // They can cancel the match instead of waiting for our reply.
        if self.received == Some(Resume)
            && let Some(next) = queue.pop()
        {
            return Err(if next.kind == Kind::Cancel {
                Failure::Disconnected
            } else {
                Failure::Unexpected
            });
        }
        // A lobby request gets a reply even while we are editing a local note.
        let reply = match (self.received, action) {
            (Some(Lobby), _) => Lobby,
            (_, Some(vote)) => vote,
            (_, None) => return Ok(false),
        };
        queue.push(Item::new(Kind::Decision, visit, sample, &[reply as u32])?)?;
        self.sent = Some(reply);
        Ok(true)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::lan::queue::MAX_PACKET;

    fn decision(word: u32) -> Item {
        Item::new(Kind::Decision, 2, 73, &[word]).unwrap()
    }

    fn deliver(from: &mut Queue, to: &mut Queue) {
        let mut packet = [0; MAX_PACKET];
        let n = from.packet(10, &mut packet);
        assert!(to.receive(&packet[..n]).unwrap());
        from.mark_sent(10);
    }

    fn pair(messages: &[Item]) -> (Queue, Queue) {
        let mut local = Queue::new(1, 0).unwrap();
        let mut peer = Queue::new(1, 1).unwrap();
        for &message in messages {
            peer.push(message).unwrap();
        }
        deliver(&mut peer, &mut local);
        (local, peer)
    }

    #[test]
    fn a_local_vote_is_final_and_a_repeated_click_sends_nothing() {
        for (local, later, word) in [(Resume, Lobby, 0), (Lobby, Resume, 1)] {
            for (remote, outcome) in [(0, local), (1, Lobby)] {
                let (mut queue, mut peer) = pair(&[]);
                let mut votes = Votes::default();
                assert!(votes.exchange(&mut queue, 2, 73, Some(local)).unwrap());
                assert!(!votes.exchange(&mut queue, 2, 73, Some(later)).unwrap());
                assert_eq!(votes.status(), Pause::Waiting);
                assert_eq!(votes.status().leave_mission(), None);
                deliver(&mut queue, &mut peer);
                assert_eq!(peer.pop(), Some(decision(word)));
                assert_eq!(peer.pop(), None);

                peer.push(decision(remote)).unwrap();
                let next = Item::new(Kind::Resume, 2, 73, &[123]).unwrap();
                peer.push(next).unwrap();
                deliver(&mut peer, &mut queue);
                for action in [None, Some(later)] {
                    assert!(!votes.exchange(&mut queue, 2, 73, action).unwrap());
                    assert_eq!(votes.status(), Pause::Decided(outcome));
                    assert_eq!(votes.status().leave_mission(), Some(outcome == Lobby));
                }
                assert_eq!(queue.pop(), Some(next));
            }
        }
    }

    #[test]
    fn a_ready_peer_waits_for_the_local_choice() {
        for (choice, word) in [(Resume, 0), (Lobby, 1)] {
            let (mut queue, mut peer) = pair(&[decision(0)]);
            let mut votes = Votes::default();
            assert!(!votes.exchange(&mut queue, 2, 73, None).unwrap());
            assert_eq!(votes.status(), Pause::PartnerReady);
            assert_eq!(votes.status().leave_mission(), None);
            assert!(votes.exchange(&mut queue, 2, 73, Some(choice)).unwrap());
            assert_eq!(votes.status(), Pause::Decided(choice));
            deliver(&mut queue, &mut peer);
            assert_eq!(peer.pop(), Some(decision(word)));
        }
    }

    #[test]
    fn peer_leave_gets_one_reply_even_during_note_entry_or_a_resume_click() {
        let next = Item::new(Kind::Closed, 2, 73, &[2]).unwrap();
        for action in [None, Some(Resume), Some(Lobby)] {
            let (mut queue, mut peer) = pair(&[decision(1), next]);
            let mut votes = Votes::default();
            assert!(votes.exchange(&mut queue, 2, 73, action).unwrap());
            assert_eq!(votes.status(), Pause::Decided(Lobby));
            assert!(!votes.exchange(&mut queue, 2, 73, Some(Lobby)).unwrap());
            assert_eq!(queue.pop(), Some(next));
            deliver(&mut queue, &mut peer);
            assert_eq!(peer.pop(), Some(decision(1)));
            assert_eq!(peer.pop(), None);
        }
    }

    #[test]
    fn cancellation_and_out_of_order_messages_precede_any_local_reply() {
        let cancel = Item::new(Kind::Cancel, 2, 73, &[]).unwrap();
        let stale = Item::new(Kind::Decision, 1, 73, &[1]).unwrap();
        for (incoming, reason) in [
            (&[cancel][..], Failure::Disconnected),
            (&[decision(0), cancel], Failure::Disconnected),
            (&[decision(0), decision(0)], Failure::Unexpected),
            (&[stale], Failure::Unexpected),
            (&[decision(2)], Failure::Invalid),
        ] {
            let (mut queue, _) = pair(incoming);
            let mut votes = Votes::default();
            assert_eq!(votes.exchange(&mut queue, 2, 73, Some(Resume)), Err(reason));
            assert_eq!(votes.status().leave_mission(), None);
            assert!(queue.flushed());
        }
        assert_eq!(Pause::Failed.leave_mission(), Some(true));
    }

    #[test]
    fn a_refused_send_cannot_finalize_an_agreement() {
        let (mut queue, _) = pair(&[decision(0)]);
        while !queue.full() {
            queue.push(decision(0)).unwrap();
        }
        let mut votes = Votes::default();
        assert_eq!(
            votes.exchange(&mut queue, 2, 73, Some(Resume)),
            Err(Failure::Unexpected)
        );
        assert_eq!(votes.status(), Pause::PartnerReady);
    }
}
