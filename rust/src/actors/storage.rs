//! An ID is issued before initialization. Publication happens after it.
//! A child built by the initializer can legitimately precede its parent.
use super::{Actor, HEAD, Records, Scheduler, roster};
use crate::actors::fields;

const ORDERED: u32 = 0x10000000;
pub const RETIRING: u32 = 0x04000000;
pub const SILENT: u32 = 0x08000000;
pub const CHANNEL_ACTIVE: u32 = 0x00400000;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Cause {
    Command,
    World,
}

impl Cause {
    fn from_flags(flags: u32) -> Option<Self> {
        if flags & SILENT != 0 {
            None
        } else if flags & RETIRING != 0 {
            Some(Self::Command)
        } else {
            Some(Self::World)
        }
    }
}

/// A script may count an objective, replace the current voice or create
/// another actor. It sees the live identity. Only sweep frees the storage.
pub fn retire(
    r: Records<'_>,
    actor: Actor,
    script: impl FnOnce(u32, Cause, bool),
    stop: impl FnOnce(i8),
) {
    if actor.id(r) == 0 {
        return;
    }
    if let Some(cause) = Cause::from_flags(actor.flags(r)) {
        let program = r.u32(actor.key() + fields::RETIRE_SCRIPT);
        if program != 0 {
            script(program, cause, actor.handler(r) == super::handler::AIMING);
        }
    }
    if actor.flags(r) & CHANNEL_ACTIVE != 0 {
        stop(r.u8(actor.key() + fields::VOICE) as i8);
    }
    r.set_u32(actor.key() + fields::ID, 0);
}

pub trait Construction {
    fn handler(&self, r: Records<'_>) -> u32;
    fn size(&self, r: Records<'_>, handler: u32) -> u32;
    fn initialize(&self, r: Records<'_>, handler: u32, actor: Actor);
}
pub trait Pool {
    fn allocate(&self, bytes: u32) -> Actor;
    fn retire(&self, r: Records<'_>, actor: Actor);
    fn release(&self, r: Records<'_>, handler: u32, actor: Actor);
    fn free(&self, actor: Actor);
}

impl Scheduler {
    /// Replay sees all issued IDs, including an actor whose initializer
    /// has not yet returned. Its children can reach the roster first.
    pub fn last_issued(&self) -> u32 {
        self.with(|s| s.last_issued)
    }

    #[cfg(all(feature = "module-tests", not(test)))]
    pub(crate) fn seed_serial(&self, value: u32) {
        self.with(|s| s.last_issued = value);
    }

    fn issue(&self, r: Records<'_>, actor: Actor) {
        let id = self.with(|s| {
            // The original unsigned counter wraps through zero. Tags on
            // an actor's own ID never change the next issued value.
            s.last_issued = s.last_issued.wrapping_add(1);
            s.last_issued
        });
        r.set_u32(actor.key() + fields::ID, id);
    }

    fn append(&self, r: Records<'_>, actor: Actor) {
        self.with(|s| {
            // Some callers start with a prebuilt list. Discover its last
            // node only on adoption, never once for each appended actor.
            let prior = s.tail.or_else(|| roster(r).last());
            r.set_u32(prior.map_or(HEAD, Actor::key), actor.key());
            s.tail = Some(actor);
            r.set_u32(actor.key(), 0);
        });
    }

    /// The plain allocation path publishes immediately. A splitting shot
    /// restores these two words after copying its parent's other fields.
    pub fn allocate(&self, r: Records<'_>, pool: &impl Pool, bytes: u32) -> Actor {
        let actor = pool.allocate(bytes);
        self.issue(r, actor);
        self.append(r, actor);
        actor
    }

    pub fn create(&self, r: Records<'_>, pool: &impl Pool, request: &impl Construction) -> Actor {
        let bytes = request.size(r, request.handler(r));
        let actor = pool.allocate(bytes);
        // A mission request can change its handler during size or allocation.
        let handler = request.handler(r);
        r.set_u32(actor.key() + fields::HANDLER, handler);
        self.issue(r, actor);
        request.initialize(r, handler, actor);
        self.append(r, actor);
        actor
    }

    pub fn order(&self, r: Records<'_>, pool: &impl Pool, request: &impl Construction) -> u32 {
        let actor = self.create(r, pool, request);
        actor.set_flags(r, actor.flags(r) | ORDERED);
        actor.id(r)
    }

    pub fn clear(&self, r: Records<'_>, pool: &impl Pool) {
        // Retirement scripts can add other actors that must be retired too.
        for actor in roster(r) {
            if actor.id(r) != 0 {
                actor.set_flags(r, actor.flags(r) | RETIRING);
                pool.retire(r, actor);
            }
        }
        self.sweep(r, pool);
        // Release callbacks may still have allocated wreckage above.
        self.with(|s| s.last_issued = 0);
        r.clear_player(0);
        r.clear_player(1);
    }

    /// Walk the original successor, but reconnect the live one. If the
    /// last actor creates a wreck during release, that wreck belongs to
    /// the next pass. It must remain reachable from the roster head.
    pub fn sweep(&self, r: Records<'_>, pool: &impl Pool) {
        let mut previous = None;
        let mut current = Actor::at(r.u32(HEAD));
        while let Some(actor) = current {
            current = actor.next(r);
            if actor.id(r) != 0 {
                previous = Some(actor);
                continue;
            }
            if actor.flags(r) & ORDERED != 0 {
                super::orders::release(r, actor);
            }
            pool.release(r, actor.handler(r), actor);
            let successor = actor.next(r);
            self.with(|s| {
                r.set_u32(
                    previous.map_or(HEAD, Actor::key),
                    successor.map_or(0, Actor::key),
                );
                if successor.is_none() {
                    s.tail = previous;
                }
                s.retries.detach(actor);
            });
            pool.free(actor);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    use core::cell::Cell;

    const A: u32 = 0x510000;
    const B: u32 = A + 0x100;
    const C: u32 = B + 0x100;
    const REQUEST: u32 = A + 0x400;
    struct World<'a> {
        scheduler: &'a Scheduler,
        r: Records<'a>,
        next: Cell<u32>,
        freed: Cell<u32>,
    }
    impl Construction for World<'_> {
        fn handler(&self, r: Records<'_>) -> u32 {
            r.u32(REQUEST)
        }
        fn size(&self, r: Records<'_>, handler: u32) -> u32 {
            assert_eq!(r.u32(REQUEST), 1);
            assert_eq!(handler, 1);
            128
        }
        fn initialize(&self, r: Records<'_>, handler: u32, parent: Actor) {
            assert_eq!(handler, 2);
            assert_eq!(parent.id(r), 1);
            assert_eq!(self.scheduler.last_issued(), 1);
            assert_eq!(r.u32(HEAD), 0);
            let child = self.scheduler.allocate(r, self, 128);
            assert_eq!(child.id(r), 2);
            assert_eq!(self.scheduler.last_issued(), 2);
            assert_eq!(r.u32(HEAD), B);
        }
    }
    impl Pool for World<'_> {
        fn allocate(&self, n: u32) -> Actor {
            assert_eq!(n, 128);
            self.r.set_u32(REQUEST, 2);
            let key = self.next.get();
            self.next.set(key + 0x100);
            Actor::at(key).unwrap()
        }
        fn retire(&self, _: Records<'_>, a: Actor) {
            if a.key() == A {
                // A retirement callback can still change the release handler.
                self.r.set_u32(a.key() + 4, 4);
            }
            self.r.set_u32(a.key() + 8, 0);
        }
        fn release(&self, r: Records<'_>, handler: u32, a: Actor) {
            if a.key() == A && handler == 4 {
                let wreck = self.scheduler.allocate(r, self, 128);
                assert_eq!(wreck.key(), C);
                assert_eq!(self.scheduler.last_issued(), 3);
                self.retire(r, wreck);
            }
        }
        fn free(&self, _: Actor) {
            self.freed.set(self.freed.get() + 1);
        }
    }
    #[test]
    fn only_a_silent_retirement_skips_the_hook() {
        for high in 0..=255u32 {
            let expected = match high & 12 {
                0 => Some(Cause::World),
                4 => Some(Cause::Command),
                _ => None,
            };
            for low in [0, 0x00400000, 0x00ffffff] {
                assert_eq!(Cause::from_flags(high << 24 | low), expected);
            }
        }
    }

    #[test]
    fn a_script_sees_the_live_id_and_can_replace_the_voice() {
        fixture(0x500000, 0x10000, |r| {
            let actor = Actor::at(0x500100).unwrap();
            let key = actor.key();
            r.set_u32(key + 4, 3);
            r.set_u32(key + 8, 0x80000022);
            r.set_u32(key + 152, 44);
            r.set_u8(key + 34, 8);
            let mut heard = None;
            retire(
                r,
                actor,
                |program, cause, aiming| {
                    assert_eq!(actor.id(r), 0x80000022);
                    assert_eq!((program, cause, aiming), (44, Cause::World, true));
                    r.set_u8(key + 34, 254);
                    actor.set_flags(r, CHANNEL_ACTIVE);
                },
                |handle| {
                    assert_eq!(actor.id(r), 0x80000022);
                    heard = Some(handle);
                },
            );
            assert_eq!(heard, Some(-2));
            assert_eq!(actor.id(r), 0);
            retire(r, actor, |_, _, _| panic!(), |_| panic!());
            r.set_u32(key + 8, 5);
            actor.set_flags(r, RETIRING | SILENT | CHANNEL_ACTIVE);
            retire(r, actor, |_, _, _| panic!(), |id| assert_eq!(id, -2));
            assert_eq!(actor.id(r), 0);
        });
    }

    #[test]
    fn child_precedes_parent_and_wreck_survives_the_current_pass() {
        fixture(0x4a0000, 0x80000, |r| {
            let w = World {
                scheduler: r.scheduler,
                r,
                next: Cell::new(A),
                freed: Cell::new(0),
            };
            r.set_u32(super::super::SESSION, REQUEST);
            w.scheduler.begin(r);
            // This actor has an order flag but no matching stored template.
            r.set_u32(0x4a2fbc, REQUEST + 16);
            r.set_u32(REQUEST, 1);
            assert_eq!(w.scheduler.order(r, &w, &w), 1);
            assert_eq!(roster(r).map(Actor::key).collect::<Vec<_>>(), [B, A]);
            w.scheduler.clear(r, &w);
            assert_eq!(w.scheduler.last_issued(), 0);
            assert_eq!(w.freed.get(), 2);
            assert_eq!(roster(r).map(Actor::key).collect::<Vec<_>>(), [C]);
            w.scheduler.sweep(r, &w);
            assert_eq!(w.freed.get(), 3);
            assert_eq!(r.u32(HEAD), 0);
            assert_eq!(w.scheduler.with(|s| s.tail), None);
        });
    }

    #[test]
    fn serial_survives_address_reuse_and_wraps_only_at_word_width() {
        // Only the actor and session pages exist. The scheduler does not
        // need a separate page to issue or reset an ID.
        fixture(0x500000, 0x20000, |r| {
            let w = World {
                scheduler: r.scheduler,
                r,
                next: Cell::new(A),
                freed: Cell::new(0),
            };
            r.set_u32(super::super::SESSION, REQUEST);
            w.scheduler.begin(r);
            let first = w.scheduler.allocate(r, &w, 128);
            let old = first.id(r);
            r.set_u32(first.key() + fields::ID, 0);
            w.scheduler.sweep(r, &w);
            assert_eq!(w.freed.get(), 1);

            w.next.set(A);
            w.scheduler.with(|s| s.last_issued = 0x10000);
            let replacement = w.scheduler.allocate(r, &w, 128);
            assert_eq!(replacement, first);
            assert_eq!(replacement.id(r), old + 0x10000);

            w.scheduler.with(|s| s.last_issued = u32::MAX - 1);
            for expected in [u32::MAX, 0, 1] {
                assert_eq!(w.scheduler.allocate(r, &w, 128).id(r), expected);
                assert_eq!(w.scheduler.last_issued(), expected);
            }
            w.scheduler.begin(r);
            assert_eq!(w.scheduler.last_issued(), 0);
            w.next.set(A);
            assert_eq!(w.scheduler.allocate(r, &w, 128).id(r), 1);
        });
    }

    #[test]
    fn new_mission_forgets_the_old_selection_and_pending_command() {
        fixture(0x4a0000, 0x80000, |r| {
            let scheduler = r.scheduler;
            r.set_u32(super::super::SESSION, REQUEST);
            scheduler.begin(r);
            let actor = Actor::at(A).unwrap();
            for i in 0..4 {
                r.set_u16(super::super::messages::slot(actor, i), 1);
            }
            scheduler.with(|s| {
                assert!(s.events.due(1200));
                assert!(!s.events.due(0));
                assert!(s.retries.send(r, actor, 66, 8, true));
            });
            scheduler.begin(r);
            r.set_u16(A + 12, 0);
            scheduler.with(|s| {
                assert!(s.events.due(0));
                s.retries.advance(r, 600);
            });
            assert_eq!(r.u16(A + 12), 0);
        });
    }
}
