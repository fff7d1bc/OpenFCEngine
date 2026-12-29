//! Two bounded queues over datagrams. Data packets start with the oldest
//! unacknowledged item and carry as many successors as fit. A lost tap
//! therefore appears again on the next data send, including on an idle retry.
//! Sequence numbers belong to a connection, across pauses and rematches.
use super::{Failure, Item, Kind, PROTOCOL, Result, WORDS};
use alloc::collections::VecDeque;

pub(crate) mod timing;

pub const MAX_PACKET: usize = 1200;
const HEADER: usize = 24;
const ITEM: usize = 12;
const WINDOW: usize = 32;
const HISTORY: usize = 8;
const RETRY_MS: u64 = 12;
const HEARTBEAT_MS: u64 = 500;

#[derive(PartialEq, Eq)]
enum Ack {
    None,
    Deferred,
    Immediate,
}

pub struct Queue {
    token: u64,
    seat: u8,
    /// Number the other player has acknowledged, and number we have accepted.
    sent: u32,
    received: u32,
    pending: VecDeque<Item>,
    available: VecDeque<Item>,
    history: VecDeque<Item>,
    last_send: Option<u64>,
    dirty: bool,
    ack: Ack,
}

fn item_bytes(item: &Item) -> usize {
    ITEM + 4 * item.count as usize
}

fn get(bytes: &[u8], at: usize) -> u32 {
    u32::from_le_bytes(bytes[at..at + 4].try_into().unwrap())
}

impl Queue {
    pub fn new(token: u64, seat: u8) -> Result<Self> {
        if token == 0 || seat >= 2 {
            return Err(Failure::Invalid);
        }
        Ok(Self {
            token,
            seat,
            sent: 0,
            received: 0,
            pending: VecDeque::new(),
            available: VecDeque::new(),
            history: VecDeque::new(),
            last_send: None,
            dirty: true,
            ack: Ack::None,
        })
    }

    pub fn full(&self) -> bool {
        self.pending.len() == WINDOW
    }

    pub fn flushed(&self) -> bool {
        self.pending.is_empty()
    }

    pub fn push(&mut self, item: Item) -> Result<()> {
        if self.full()
            || self
                .sent
                .checked_add(self.pending.len() as u32 + 1)
                .is_none()
        {
            return Err(Failure::Unexpected);
        }
        self.pending.push_back(item);
        self.dirty = true;
        Ok(())
    }

    pub fn cancelled(&self) -> bool {
        self.available
            .front()
            .is_some_and(|item| item.kind == Kind::Cancel)
    }

    pub fn pop(&mut self) -> Option<Item> {
        let item = self.available.pop_front()?;
        if self.history.len() == HISTORY {
            self.history.pop_front();
        }
        self.history.push_back(item);
        Some(item)
    }

    // Keep a deferred reply on the original retry deadline even if an
    // incoming ACK removes our last pending item before that deadline.
    fn due(&self, now: u64) -> bool {
        let interval = if self.flushed() && self.ack != Ack::Deferred {
            HEARTBEAT_MS
        } else {
            RETRY_MS
        };
        self.dirty
            || self
                .last_send
                .is_none_or(|last| now.saturating_sub(last) >= interval)
    }

    /// Build a little-endian packet in a caller-owned buffer. A successful
    /// send is reported separately so a busy device cannot eat an ack.
    pub fn packet(&self, now: u64, out: &mut [u8; MAX_PACKET]) -> usize {
        let due = self.due(now);
        if !due && self.ack != Ack::Immediate {
            return 0;
        }
        out[..4].copy_from_slice(b"OFPL");
        out[4..8].copy_from_slice(&[PROTOCOL, self.seat, 0, 0]);
        out[8..16].copy_from_slice(&self.token.to_le_bytes());
        out[16..20].copy_from_slice(&self.received.to_le_bytes());
        out[20..24].copy_from_slice(&self.sent.to_le_bytes());
        if !due {
            return HEADER;
        }
        let mut at = HEADER;
        for m in &self.pending {
            if at + item_bytes(m) > MAX_PACKET {
                break;
            }
            out[6] += 1;
            out[at..at + 4].copy_from_slice(&[m.kind as u8, m.count, 0, 0]);
            out[at + 4..at + 8].copy_from_slice(&m.visit.to_le_bytes());
            out[at + 8..at + 12].copy_from_slice(&m.index.to_le_bytes());
            at += ITEM;
            for word in &m.words[..m.count as usize] {
                out[at..at + 4].copy_from_slice(&word.to_le_bytes());
                at += 4;
            }
        }
        at
    }

    pub fn mark_sent(&mut self, now: u64) {
        // A header sent while data is outstanding must not postpone its retry.
        if self.flushed() || self.due(now) {
            self.last_send = Some(now);
        }
        self.dirty = false;
        self.ack = Ack::None;
    }

    // Advancing a partial ACK only needs an immediate data send when
    // dropping the prefix makes room for a previously unsent item.
    fn exposes_item(&self, acknowledged: usize) -> bool {
        let mut bytes = HEADER;
        let mut freed = 0;
        for (i, item) in self.pending.iter().enumerate() {
            let size = item_bytes(item);
            bytes += size;
            if i < acknowledged {
                freed += size;
            }
            if bytes > MAX_PACKET {
                return bytes - freed <= MAX_PACKET;
            }
        }
        false
    }

    /// A foreign or delayed session cannot refresh the peer's timeout.
    /// Validate the complete packet before publishing any of its contents.
    pub fn receive(&mut self, bytes: &[u8]) -> Result<bool> {
        if bytes.len() < HEADER
            || bytes.len() > MAX_PACKET
            || &bytes[..4] != b"OFPL"
            || bytes[4] != PROTOCOL
            || bytes[5] != self.seat ^ 1
            || bytes[8..16] != self.token.to_le_bytes()
        {
            return Ok(false);
        }
        let count = bytes[6] as usize;
        let ack = get(bytes, 16);
        let first = get(bytes, 20);
        if count > WINDOW
            || bytes[7] != 0
            || first > self.received
            || ack > self.sent + self.pending.len() as u32
            || first.checked_add(count as u32).is_none()
        {
            return Err(Failure::Invalid);
        }
        let mut at = HEADER;
        let mut fresh = [None; WINDOW];
        let mut added = 0;
        for i in 0..count {
            if bytes.len() - at < ITEM {
                return Err(Failure::Invalid);
            }
            let kind = Kind::decode(bytes[at]).ok_or(Failure::Invalid)?;
            let len = bytes[at + 1] as usize;
            if len > WORDS || bytes[at + 2..at + 4] != [0, 0] || bytes.len() - at < ITEM + len * 4 {
                return Err(Failure::Invalid);
            }
            let mut item = Item::new(kind, get(bytes, at + 4), get(bytes, at + 8), &[])?;
            at += ITEM;
            item.count = len as u8;
            for v in &mut item.words[..len] {
                *v = get(bytes, at);
                at += 4;
            }
            let sequence = first + i as u32;
            if sequence < self.received {
                let previous = (self.received - sequence - 1) as usize;
                if let Some(old) = self
                    .available
                    .iter()
                    .rev()
                    .chain(self.history.iter().rev())
                    .nth(previous)
                    && old != &item
                {
                    return Err(Failure::Conflict);
                }
            } else if self.available.len() + added < WINDOW {
                fresh[added] = Some(item);
                added += 1;
            }
        }
        if at != bytes.len() {
            return Err(Failure::Invalid);
        }
        if ack > self.sent {
            let acknowledged = (ack - self.sent) as usize;
            if acknowledged < self.pending.len() && self.exposes_item(acknowledged) {
                self.dirty = true;
            }
            self.pending.drain(..acknowledged);
            self.sent = ack;
        }
        self.available
            .extend(fresh[..added].iter().flatten().copied());
        self.received += added as u32;
        // A duplicate may be asking again for a lost ACK. While we have
        // data to send it can share the next packet. Never delay a fresh ACK.
        if count != 0 {
            if added != 0 || self.flushed() {
                self.ack = Ack::Immediate;
            } else if self.ack == Ack::None {
                self.ack = Ack::Deferred;
            }
        }
        Ok(true)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn pair() -> (Queue, Queue) {
        (Queue::new(73, 0).unwrap(), Queue::new(73, 1).unwrap())
    }
    fn send(q: &mut Queue, now: u64) -> alloc::vec::Vec<u8> {
        let mut b = [0; MAX_PACKET];
        let n = q.packet(now, &mut b);
        assert!(n > 0);
        q.mark_sent(now);
        b[..n].to_vec()
    }
    fn action(t: u32) -> Item {
        Item::new(Kind::Actions, 1, t, &[t & 1]).unwrap()
    }

    #[test]
    fn new_items_get_prompt_acks_without_postponing_a_lost_send() {
        let (mut a, mut b) = pair();
        a.push(action(1)).unwrap();
        let _lost = send(&mut a, 0);
        let mut scratch = [0; MAX_PACKET];
        for (now, index) in [(2, 1), (9, 2)] {
            b.push(action(index)).unwrap();
            let fresh = send(&mut b, now);
            a.receive(&fresh).unwrap();
            // A busy socket and a duplicate in the same poll must leave the ack due.
            assert_eq!(a.packet(now, &mut scratch), HEADER);
            a.receive(&fresh).unwrap();
            let ack = send(&mut a, now + 1);
            assert_eq!(ack.len(), HEADER);
            b.receive(&ack).unwrap();
            assert!(b.flushed());
            assert_eq!(b.packet(now + 1, &mut scratch), 0);
            assert_eq!(a.pop(), Some(action(index)));
            assert!(a.pop().is_none());
        }
        assert_eq!(a.packet(RETRY_MS - 1, &mut scratch), 0);
        b.receive(&send(&mut a, RETRY_MS)).unwrap();
        assert_eq!(b.pop(), Some(action(1)));
    }

    #[test]
    fn duplicates_wait_for_new_data_or_the_original_retry() {
        for push in [false, true] {
            let (mut a, mut b) = pair();
            b.push(action(1)).unwrap();
            let old = send(&mut b, 0);
            a.receive(&old).unwrap();
            a.push(action(1)).unwrap();
            let _lost = send(&mut a, 0);
            for now in [2, 7] {
                a.receive(&old).unwrap();
                assert_eq!(a.packet(now, &mut [0; MAX_PACKET]), 0);
            }
            if push {
                a.push(action(2)).unwrap();
            }
            let packet = send(&mut a, if push { 8 } else { RETRY_MS });
            b.receive(&packet).unwrap();
            assert!(b.flushed());
            assert_eq!(b.pop(), Some(action(1)));
            assert_eq!(b.pop(), push.then_some(action(2)));
        }
    }

    #[test]
    fn a_deferred_ack_survives_a_local_flush_then_returns_to_heartbeats() {
        let (mut a, mut b) = pair();
        a.push(action(1)).unwrap();
        b.push(action(1)).unwrap();
        let ours = send(&mut a, 0);
        let theirs = send(&mut b, 0);
        a.receive(&theirs).unwrap();
        let _lost = send(&mut a, 1);
        a.receive(&theirs).unwrap();
        b.receive(&ours).unwrap();
        a.receive(&send(&mut b, 3)).unwrap();
        assert!(a.flushed() && !b.flushed());
        let mut scratch = [0; MAX_PACKET];
        assert_eq!(a.packet(RETRY_MS - 1, &mut scratch), 0);
        let ack = send(&mut a, RETRY_MS);
        assert_eq!(ack.len(), HEADER);
        b.receive(&ack).unwrap();
        assert!(b.flushed());
        assert_eq!(a.packet(RETRY_MS + HEARTBEAT_MS - 1, &mut scratch), 0);
        assert_eq!(send(&mut a, RETRY_MS + HEARTBEAT_MS).len(), HEADER);
    }

    #[test]
    fn partial_ack_only_sends_early_when_another_item_fits() {
        for batches in [1, 9] {
            let (mut a, mut b) = pair();
            a.push(action(1)).unwrap();
            b.receive(&send(&mut a, 0)).unwrap();
            let first = send(&mut b, 1);
            for i in 1..=batches {
                a.push(Item::new(Kind::Batch, 1, i, &[i; WORDS]).unwrap())
                    .unwrap();
            }
            b.receive(&send(&mut a, 2)).unwrap();
            // The first short item alone cannot make room for a ninth full batch.
            a.receive(&first).unwrap();
            assert_eq!(a.packet(3, &mut [0; MAX_PACKET]), 0);
            a.receive(&send(&mut b, 4)).unwrap();
            if batches == 9 {
                b.receive(&send(&mut a, 5)).unwrap();
                a.receive(&send(&mut b, 6)).unwrap();
            }
            assert!(a.flushed());
            assert_eq!(b.pop(), Some(action(1)));
            for i in 1..=batches {
                assert_eq!(b.pop().unwrap().index, i);
            }
            assert!(b.pop().is_none());
        }
    }

    #[test]
    fn cancellation_after_final_vote_does_not_consume_a_live_setup() {
        let visit = crate::lan::lobby::VISIT;
        for kind in [Kind::Cancel, Kind::Setup] {
            let (mut host, mut guest) = pair();
            let vote = Item::new(Kind::Vote, visit, 1, &[1, 1]).unwrap();
            let next =
                Item::new(kind, if kind == Kind::Cancel { visit } else { 1 }, 0, &[]).unwrap();
            host.push(vote).unwrap();
            host.push(next).unwrap();
            assert!(guest.receive(&send(&mut host, 1)).unwrap());
            assert!(!guest.cancelled());
            assert_eq!(guest.pop(), Some(vote));
            assert_eq!(guest.cancelled(), kind == Kind::Cancel);
            assert_eq!(guest.pop(), Some(next));
        }
    }

    #[test]
    fn a_lost_final_ack_can_be_repeated_after_locally_flushing() {
        let (mut host, mut guest) = pair();
        let leave = Item::new(Kind::Closed, 1, 42, &[0]).unwrap();
        host.push(leave).unwrap();
        guest.push(leave).unwrap();
        let from_host = send(&mut host, 0);
        let from_guest = send(&mut guest, 0);
        host.receive(&from_guest).unwrap();
        guest.receive(&from_host).unwrap();
        assert_eq!(host.pop(), Some(leave));
        assert_eq!(guest.pop(), Some(leave));
        assert!(!host.flushed() && !guest.flushed());

        let _lost = send(&mut host, 1);
        host.receive(&send(&mut guest, 1)).unwrap();
        assert!(host.flushed() && !guest.flushed());
        host.receive(&send(&mut guest, 1 + RETRY_MS)).unwrap();
        assert_eq!(host.pop(), None);
        guest.receive(&send(&mut host, 2 + RETRY_MS)).unwrap();
        assert!(host.flushed() && guest.flushed());
    }

    #[test]
    fn history_recovers_loss_reorder_and_duplicate_without_reapplying_a_tap() {
        let (mut a, mut b) = pair();
        a.push(action(1)).unwrap();
        let slow = send(&mut a, 0);
        a.push(action(2)).unwrap();
        let back = send(&mut a, 1);
        assert!(b.receive(&back).unwrap());
        assert_eq!(b.pop(), Some(action(1)));
        assert!(b.receive(&slow).unwrap());
        assert!(b.receive(&back).unwrap());
        assert_eq!(b.pop(), Some(action(2)));
        assert!(b.pop().is_none());
        let _lost_ack = send(&mut b, 2);
        let mut scratch = [0; MAX_PACKET];
        assert_eq!(a.packet(5, &mut scratch), 0);
        assert!(b.receive(&send(&mut a, 15)).unwrap());
        assert!(a.receive(&send(&mut b, 16)).unwrap());
        assert!(a.flushed());
        assert!(b.pop().is_none());
    }

    #[test]
    fn duplicate_with_different_value_stops_the_session() {
        let (mut a, mut b) = pair();
        a.push(action(1)).unwrap();
        let mut bytes = send(&mut a, 0);
        b.receive(&bytes).unwrap();
        *bytes.last_mut().unwrap() ^= 8;
        assert_eq!(b.receive(&bytes), Err(Failure::Conflict));
        assert_eq!(b.pop(), Some(action(1)));
        assert_eq!(b.receive(&bytes), Err(Failure::Conflict));
    }

    #[test]
    fn reject_an_incomplete_batch_before_publishing_the_first_item() {
        let (mut a, mut b) = pair();
        a.push(action(1)).unwrap();
        a.push(action(2)).unwrap();
        let bytes = send(&mut a, 0);
        for n in 0..bytes.len() {
            assert_ne!(b.receive(&bytes[..n]), Ok(true));
            assert!(b.pop().is_none());
        }
        for (index, value) in [
            (7, 1),
            (6, 33),
            (16, 1),
            (20, 1),
            (24, 255),
            (25, 33),
            (26, 1),
            (28, 0),
        ] {
            let mut bad = bytes.clone();
            bad[index] = value;
            assert_eq!(b.receive(&bad), Err(Failure::Invalid));
            assert!(b.pop().is_none());
        }
        assert!(!Queue::new(74, 1).unwrap().receive(&bytes).unwrap());
        assert!(!a.receive(&bytes).unwrap());
    }

    #[test]
    fn loading_can_fill_both_windows_and_resume_after_a_short_gap() {
        let (mut a, mut b) = pair();
        for n in 0..WINDOW {
            a.push(Item::new(Kind::Batch, 1, n as u32, &[n as u32; WORDS]).unwrap())
                .unwrap();
        }
        assert!(a.full());
        for t in 0..8 {
            b.receive(&send(&mut a, 20 * t)).unwrap();
            a.receive(&send(&mut b, 20 * t + 1)).unwrap();
            if a.flushed() {
                break;
            }
        }
        assert!(a.flushed());
        a.push(action(40)).unwrap();
        b.receive(&send(&mut a, 180)).unwrap();
        a.receive(&send(&mut b, 181)).unwrap();
        assert!(!a.flushed());
        for n in 0..WINDOW {
            assert_eq!(b.pop().unwrap().index, n as u32);
        }
        b.receive(&send(&mut a, 200)).unwrap();
        assert_eq!(b.pop(), Some(action(40)));
    }
}
