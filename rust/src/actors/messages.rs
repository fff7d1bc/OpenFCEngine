//! Mission commands have one common four-slot inbox per actor. Sixteen
//! additional deliveries can wait for room. A dead recipient still occupies
//! its retry slot until the next due time, even if its key has been reused.
use super::{Actor, Records, roster};
use crate::actors::fields;

pub(crate) mod method;
pub(crate) use method::Method;

const PERIOD: u16 = 600;
const RETRIES: usize = 16;
pub const INBOX: u32 = 4;
const PLAYER_PROXY: u8 = 18;
const COMPOUND_PART: u8 = 21;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Message {
    pub command: u8,
    pub value: u8,
}

#[derive(Clone, Copy)]
struct Recipient {
    actor: Actor,
    id: u32,
}

#[derive(Clone, Copy)]
struct Deferred {
    recipient: Option<Recipient>,
    message: Message,
    remaining: u16,
}

pub struct Queue([Option<Deferred>; RETRIES]);

pub fn slot(actor: Actor, index: u32) -> u32 {
    debug_assert!(index < INBOX);
    actor.key() + fields::INBOX + 2 * index
}

/// An inbox command is live until its handler finishes. Some handlers
/// publish state before sampling the argument, so keep its address.
#[derive(Clone, Copy)]
pub struct Incoming {
    pub command: u8,
    pub index: u32,
    argument: u32,
}

impl Incoming {
    pub fn value(self, r: Records<'_>) -> u8 {
        r.u8(self.argument)
    }
}

/// Return true to consume the command after handling it. Effects may
/// change another message. Shift the live tail and revisit this slot,
/// leaving all unhandled commands in their original order.
pub fn consume(r: Records<'_>, actor: Actor, mut handle: impl FnMut(Incoming) -> bool) {
    let mut index = 0;
    while index < INBOX {
        let at = slot(actor, index);
        let command = r.u8(at);
        if command == 0 {
            break;
        }
        if handle(Incoming {
            command,
            index,
            argument: at + 1,
        }) {
            remove(r, actor, index);
        } else {
            index += 1;
        }
    }
}

fn remove(r: Records<'_>, actor: Actor, index: u32) {
    // Reload the live tail only after effects have returned. The
    // trailing argument byte survives removal of its command.
    for j in index + 1..INBOX {
        r.set_u16(slot(actor, j - 1), r.u16(slot(actor, j)));
    }
    r.set_u8(slot(actor, INBOX - 1), 0);
}

fn accepts(class: u8, command: u32) -> bool {
    match class {
        2 | 3 | 4 | 7 | 15 | 23 => false,
        PLAYER_PROXY | COMPOUND_PART => matches!(command, 60..=69 | 100 | 101),
        _ => true,
    }
}

fn deliver(r: Records<'_>, actor: Actor, command: u32, value: u32) -> bool {
    // A filtered command is acknowledged and never retried. Test the
    // complete script word before storing the low bytes.
    if !accepts(actor.class(r), command) {
        return true;
    }
    for i in 0..INBOX {
        let address = slot(actor, i);
        if r.u8(address) == 0 {
            r.set_u16(address, u16::from_le_bytes([command as u8, value as u8]));
            return true;
        }
    }
    false
}

impl Queue {
    pub const fn new() -> Self {
        Self([None; RETRIES])
    }

    /// Once the pool owns this address, even reading the old ID can be
    /// invalid. Break the link before the allocation is returned. Keeping
    /// the slot makes a concurrent overflow observe the same capacity.
    pub fn detach(&mut self, actor: Actor) {
        for entry in self.0.iter_mut().flatten() {
            if entry.recipient.is_some_and(|dest| dest.actor == actor) {
                entry.recipient = None;
            }
        }
    }

    pub fn send(
        &mut self,
        r: Records<'_>,
        actor: Actor,
        command: u32,
        value: u32,
        defer: bool,
    ) -> bool {
        if deliver(r, actor, command, value) {
            return true;
        }
        if !defer {
            return false;
        }
        let Some(place) = self.0.iter_mut().find(|x| x.is_none()) else {
            return false;
        };
        *place = Some(Deferred {
            recipient: Some(Recipient {
                actor,
                id: actor.id(r),
            }),
            message: Message {
                command: command as u8,
                value: value as u8,
            },
            remaining: PERIOD,
        });
        true
    }

    /// Keep physical order. A long step renews an overdue timer by just
    /// one period. The remainder can therefore be due again next tick.
    pub fn advance(&mut self, r: Records<'_>, elapsed: u16) {
        for place in &mut self.0 {
            let Some(entry) = place else {
                continue;
            };
            entry.remaining = entry.remaining.wrapping_sub(elapsed);
            if entry.remaining as i16 > 0 {
                continue;
            }
            entry.remaining = entry.remaining.wrapping_add(PERIOD);
            if let Some(Recipient { actor, id }) = entry.recipient
                && r.readable(actor.key(), 25)
                && actor.id(r) == id
                && !deliver(
                    r,
                    actor,
                    entry.message.command.into(),
                    entry.message.value.into(),
                )
            {
                continue;
            }
            *place = None;
        }
    }

    pub fn broadcast(
        &mut self,
        r: Records<'_>,
        selector: Selector,
        key: u32,
        command: u32,
        value: u32,
    ) {
        for actor in roster(r) {
            let candidate = match selector {
                Selector::Number => u32::from(actor.number(r)),
                Selector::Group => u32::from(r.u8(actor.key() + fields::GROUP)),
                Selector::Team => u32::from(actor.team(r)),
            };
            if candidate == key && actor.id(r) != 0 {
                self.send(r, actor, command, value, true);
            }
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Selector {
    Number,
    Group,
    Team,
}

#[derive(Debug, PartialEq, Eq)]
pub enum Destination {
    Ignore,
    Region,
    Rule,
    List(Selector),
}

pub fn destination(selector: u32, command: u32) -> Destination {
    match (selector, command) {
        (0, 105) => Destination::Ignore,
        (0, 124) => Destination::Region,
        (0, 126) => Destination::Rule,
        (0, _) => Destination::List(Selector::Number),
        (1, _) => Destination::List(Selector::Group),
        _ => Destination::List(Selector::Team),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{actors::HEAD, records::fixture};

    #[test]
    fn effects_precede_compaction_and_a_zero_stops_the_scan() {
        fixture(0x10000, 256, |r| {
            let actor = Actor::at(0x10000).unwrap();
            for (i, pair) in [0x1001, 0x2002, 0x3003, 0x4004].into_iter().enumerate() {
                r.set_u16(slot(actor, i as u32), pair);
            }
            let mut visits = vec![];
            consume(r, actor, |msg| {
                visits.push((msg.index, msg.command, msg.value(r)));
                if msg.command == 2 {
                    assert_eq!(r.u16(slot(actor, 1)), 0x2002);
                    r.set_u16(slot(actor, 2), 0x5005);
                }
                matches!(msg.command, 2 | 5)
            });
            assert_eq!(visits, [(0, 1, 16), (1, 2, 32), (1, 5, 80), (1, 4, 64)]);
            assert_eq!(
                [0, 1, 2, 3].map(|i| r.u16(slot(actor, i))),
                [0x1001, 0x4004, 0x4000, 0x4000]
            );
            r.set_u16(slot(actor, 3), 0x5005);
            consume(r, actor, |msg| {
                assert_ne!(msg.command, 5);
                true
            });
            assert_eq!(r.u16(slot(actor, 1)), 0x5005);
        });
    }

    fn blocked(r: Records<'_>, key: u32, id: u32) -> Actor {
        let a = Actor::at(key).unwrap();
        r.set_u32(key + fields::ID, id);
        for i in 0..INBOX {
            r.set_u16(slot(a, i), 0x0711);
        }
        a
    }

    #[test]
    fn filter_before_truncating_and_search_physical_holes() {
        fixture(0x10000, 0x1000, |r| {
            let a = blocked(r, 0x10000, 1);
            let mut queue = Queue::new();
            for class in 0..=u8::MAX {
                r.set_u8(a.key() + 22, class);
                for cmd in (0..=256u32).chain([0x13c, u32::MAX]) {
                    let allowed = match class {
                        2 | 3 | 4 | 7 | 15 | 23 => false,
                        18 | 21 => (60..70).contains(&cmd) || cmd == 100 || cmd == 101,
                        _ => true,
                    };
                    r.set_u16(slot(a, 2), 0x4500);
                    assert!(queue.send(r, a, cmd, 0x1ab, true));
                    let expected = if allowed {
                        0xab00 | u16::from(cmd as u8)
                    } else {
                        0x4500
                    };
                    assert_eq!(r.u16(slot(a, 2)), expected);
                }
            }
            assert!(queue.0.iter().all(Option::is_none));
        });
    }

    #[test]
    fn retired_recipient_keeps_its_place_but_never_follows_the_pool_key() {
        fixture(0x10000, 0x1000, |r| {
            let a = blocked(r, 0x10000, 2);
            let b = blocked(r, 0x10100, 1);
            let mut q = Queue::new();
            assert!(!q.send(r, a, 60, 8, false));
            assert!(q.send(r, a, 60, 8, true));
            for i in 1..16 {
                assert!(q.send(r, b, 60, i, true));
            }
            q.detach(a);
            // Even complete identity reuse cannot redirect the message.
            let new = blocked(r, 0x10000, 2);
            r.set_u8(slot(new, 0), 0);
            q.advance(r, 599);
            assert!(!q.send(r, b, 60, 99, true));
            q.advance(r, 1);
            assert_eq!(r.u8(slot(new, 0)), 0);
            assert!(q.send(r, b, 60, 99, true));
            r.set_u8(slot(b, 1), 0);
            q.advance(r, 600);
            assert_eq!(r.u16(slot(b, 1)), 0x633c);
            assert!(q.0[0].is_none());
        });
    }

    #[test]
    fn retries_require_the_actor_header_through_the_team_byte() {
        for (size, expected) in [(24, 0), (25, 60)] {
            fixture(0x10000, size, |r| {
                let actor = blocked(r, 0x10000, 7);
                let mut queue = Queue::new();
                assert!(queue.send(r, actor, 60, 2, true));
                r.set_u8(slot(actor, 0), 0);
                queue.advance(r, PERIOD);
                assert_eq!(r.u8(slot(actor, 0)), expected);
                assert!(queue.0[0].is_none());
            });
        }
    }

    #[test]
    fn preserve_full_ids_and_wrapped_periods() {
        fixture(0x10000, 0x1000, |r| {
            let a = blocked(r, 0x10000, 2);
            let mut q = Queue::new();
            q.send(r, a, 60, 2, true);
            q.advance(r, 1250);
            assert_eq!(q.0[0].unwrap().remaining as i16, -50);
            r.set_u32(a.key() + fields::ID, 65538);
            r.set_u8(slot(a, 0), 0);
            q.advance(r, 0);
            assert_eq!(r.u8(slot(a, 0)), 0);
            assert!(q.0[0].is_none());
            r.set_u8(slot(a, 0), 11);
            q.send(r, a, 0x13c, 0x2ab, true);
            r.set_u8(slot(a, 0), 0);
            q.advance(r, u16::MAX);
            q.advance(r, 600);
            assert_eq!(r.u8(slot(a, 0)), 0);
            q.advance(r, 1);
            assert_eq!(r.u16(slot(a, 0)), 0xab3c);
        });
    }

    #[test]
    fn number_only_has_script_routes_and_nonzero_ids_receive_in_list_order() {
        use Destination::*;
        assert_eq!(destination(0, 105), Ignore);
        assert_eq!(destination(0, 124), Region);
        assert_eq!(destination(0, 126), Rule);
        assert_eq!(destination(0, 124 + 256), List(Selector::Number));
        assert_eq!(destination(1, 124), List(Selector::Group));
        assert_eq!(destination(2, 126), List(Selector::Team));
        fixture(0x500000, 65536, |r| {
            let a = blocked(r, 0x501000, u32::MAX);
            let b = blocked(r, 0x500100, 2);
            let mut q = Queue::new();
            r.set_u32(HEAD, a.key());
            r.set_u32(a.key(), b.key());
            for _ in 0..15 {
                q.send(r, b, 60, 7, true);
            }
            q.broadcast(r, Selector::Group, 0, 124, 5);
            for x in [a, b] {
                r.set_u8(slot(x, 0), 0);
            }
            q.advance(r, 600);
            assert_eq!(r.u16(slot(a, 0)), 0x057c);
            assert_eq!(r.u16(slot(b, 0)), 0x073c);
        });
    }
}
