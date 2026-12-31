//! A tick uses several passes over the same active array. The list length
//! is frozen for broadcasts and nearest-contact delivery. Commands and
//! injury processing see additions. All four read each slot on arrival.
use super::{Actor, CLOCK, Records};
use crate::actors::fields;
use crate::vitals::INJURY_PENDING;

use super::handler::{ANIMATED, FLIGHT, FORCE as FIELD, RIG as PATROL};
use core::sync::atomic::{AtomicI32, AtomicU32, Ordering::Relaxed};

// A shared screen with both local players has the largest admission budget.
pub(super) const CAPACITY: u32 = 300;

/// Selection and the passes that consume it run on the simulation thread.
/// Each word can change during a synchronous callback, even while the old
/// count is still published. Relaxed words let an iterator read just its
/// next key without locking the schedule or borrowing an array over a call.
pub(crate) struct List {
    count: AtomicI32,
    limit: AtomicI32,
    keys: [AtomicU32; CAPACITY as usize],
}

impl List {
    pub(super) const fn new() -> Self {
        Self {
            count: AtomicI32::new(0),
            limit: AtomicI32::new(0),
            keys: [const { AtomicU32::new(0) }; CAPACITY as usize],
        }
    }

    pub(crate) fn reset(&self) {
        self.set_count(0);
        self.set_limit(0);
        for key in &self.keys {
            key.store(0, Relaxed);
        }
    }

    pub fn count(&self) -> i32 {
        self.count.load(Relaxed)
    }

    pub fn limit(&self) -> i32 {
        self.limit.load(Relaxed)
    }

    pub fn get(&self, index: u32) -> Option<Actor> {
        Actor::at(self.keys[index as usize].load(Relaxed))
    }

    pub(crate) fn set_limit(&self, limit: u32) {
        assert!(limit as i32 <= CAPACITY as i32);
        self.limit.store(limit as i32, Relaxed);
    }

    pub(crate) fn set_count(&self, count: u32) {
        // A negative count is an empty pass, including after a callback.
        assert!(count as i32 <= CAPACITY as i32);
        self.count.store(count as i32, Relaxed);
    }

    pub(crate) fn set(&self, index: u32, actor: Option<Actor>) {
        self.keys[index as usize].store(actor.map_or(0, Actor::key), Relaxed);
    }
}

impl<'call> Records<'call> {
    pub(crate) fn active(self) -> &'call List {
        #[cfg(not(test))]
        let scheduler = &super::SCHEDULER;
        #[cfg(test)]
        let scheduler = self.scheduler;
        &scheduler.active
    }
}

const TICK: u32 = 6;
const DEATH: u32 = 4;
const NEAREST: u32 = 13;

/// A player leaving hover in a force field inherits the limiting axes
/// from the last vehicle and flight updates in the *same* broadcast.
/// The field and patrol handlers can also adjust the limits in place.
#[cfg_attr(feature = "module-tests", repr(C))]
#[derive(Default, Debug, Eq, PartialEq, Clone, Copy)]
pub struct Limits {
    x: u32,
    z: u32,
}

#[cfg(feature = "module-tests")]
const _: () = {
    use core::mem::{align_of, offset_of, size_of};
    assert!(size_of::<Limits>() == 8 && align_of::<Limits>() == 4);
    assert!(offset_of!(Limits, x) == 0 && offset_of!(Limits, z) == 4);
};

const FREE: u32 = 0;
const STOP: u32 = 1;
const ONE: u32 = 2;
const STEP: u32 = 3;

impl Limits {
    pub(crate) fn vehicle(changes: u32) -> Self {
        Self {
            x: FREE,
            z: if changes == 0 { STEP } else { FREE },
        }
    }

    pub(crate) fn patrol(&mut self, order: super::patrol::Order) {
        self.x = match order {
            super::patrol::Order::Resume => STOP,
            super::patrol::Order::Pursue => ONE,
        };
    }

    pub(super) fn horizontal(self, elapsed: u32) -> [Option<i32>; 2] {
        [self.x, self.z].map(|limit| match limit {
            FREE => None,
            ONE => Some(1),
            STEP => Some(elapsed as i32),
            _ => Some(0),
        })
    }

    fn before(&mut self, handler: u32) -> Option<&mut Self> {
        match handler {
            PATROL => {
                self.x = FREE;
                self.z = STOP;
                Some(self)
            }
            FLIGHT => {
                self.x = STEP;
                None
            }
            ANIMATED | FIELD => Some(self),
            _ => None,
        }
    }
}

#[derive(Clone, Copy)]
pub struct Event {
    pub method: u32,
    pub argument: u32,
    pub extra: u32,
}

impl Event {
    pub fn tick(delta: u32) -> Self {
        Self {
            argument: delta,
            ..Self::notice(TICK)
        }
    }
    fn notice(method: u32) -> Self {
        Self {
            method,
            argument: 0,
            extra: 0,
        }
    }
}

pub trait Dispatch {
    fn send(
        &mut self,
        r: Records<'_>,
        actor: Actor,
        handler: u32,
        event: Event,
        limits: Option<&mut Limits>,
    );
    fn injury(&mut self, r: Records<'_>, actor: Actor, channels: u16);
}

#[derive(Clone, Copy)]
pub enum Extent {
    Initial,
    Live,
}

/// A pass can fix the number of visits without copying the keys. A
/// synchronous callback may replace an occupant before its turn.
pub fn slots(r: Records<'_>, extent: Extent) -> impl Iterator<Item = Actor> {
    let list = r.active();
    let end = matches!(extent, Extent::Initial).then(|| list.count());
    let mut i = 0i32;
    core::iter::from_fn(move || {
        while i < end.unwrap_or_else(|| list.count()) {
            let actor = list.get(i as u32);
            i += 1;
            if actor.is_some() {
                return actor;
            }
        }
        None
    })
    .fuse()
}

pub fn participants(r: Records<'_>, extent: Extent) -> impl Iterator<Item = Actor> {
    slots(r, extent).filter(move |actor| actor.id(r) as i32 > 0)
}

pub fn broadcast(r: Records<'_>, host: &mut impl Dispatch, event: Event) {
    let mut limits = Limits::default();
    for actor in participants(r, Extent::Initial) {
        let handler = actor.handler(r);
        let release = if event.method == TICK {
            limits.before(handler)
        } else {
            None
        };
        host.send(r, actor, handler, event, release);
    }
}

pub fn health(r: Records<'_>, host: &mut impl Dispatch) {
    for actor in participants(r, Extent::Live) {
        if actor.health(r) < 0 {
            host.send(r, actor, actor.handler(r), Event::notice(DEATH), None);
        } else if actor.flags(r) & INJURY_PENDING != 0 {
            // Clear first. A synchronous effect may add another notice.
            actor.set_flags(r, actor.flags(r) & !INJURY_PENDING);
            host.injury(r, actor, actor.impact_channels(r).into());
        }
    }
}

pub fn notify_nearest(r: Records<'_>, host: &mut impl Dispatch) {
    for actor in participants(r, Extent::Initial) {
        let nearest = actor.key() + fields::NEAREST;
        if r.u32(nearest) == 0 {
            continue;
        }
        host.send(r, actor, actor.handler(r), Event::notice(NEAREST), None);
        r.set_u32(nearest, 0);
        r.set_u16(actor.key() + fields::NEAREST_GAP, 0x7f00);
    }
}

pub fn palette(r: Records<'_>) {
    const PULSE: u32 = 0x50e380 + 4 * 17;
    let phase = (r.u32(CLOCK) >> 3) & 63;
    let level = (8 + phase.min(63 - phase)).min(31);
    let half = level / 2;
    r.set_u32(PULSE, level << 11);
    r.set_u32(PULSE + 4, ((level << 16) | (half << 8) | half) << 11);
    r.set_u32(PULSE + 8, level << 19);
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    const A: u32 = 0x500100;
    const B: u32 = A + 0x100;
    const C: u32 = B + 0x100;

    #[test]
    fn current_slots_survive_reentry_but_never_a_new_mission() {
        fixture(0x500000, 0x20000, |r| {
            let list = r.active();
            let scheduler = r.scheduler;
            r.set_u32(super::super::SESSION, 0x510000);
            scheduler.begin(r);
            list.set(0, Actor::at(A));
            list.set(1, Actor::at(B));
            list.set_count(2);
            r.set_u32(B + fields::ID, 7);

            let mut initial = slots(r, Extent::Initial);
            let mut live = slots(r, Extent::Live);
            assert_eq!(initial.next(), Actor::at(A));
            assert_eq!(live.next(), Actor::at(A));
            // A callback frees the old second actor, then a different
            // actor acquires the same address in an appended slot.
            list.set(1, None);
            r.set_u32(B + fields::ID, 0x10007);
            list.set(2, Actor::at(B));
            list.set_count(3);
            assert_eq!(initial.next(), None);
            assert_eq!(live.next().map(|actor| actor.id(r)), Some(0x10007));

            list.set(CAPACITY - 1, Actor::at(C));
            scheduler.discard();
            assert_eq!((list.count(), list.limit()), (0, 0));
            assert_eq!(live.next(), None);
            scheduler.begin(r);
            assert_eq!((list.count(), list.limit()), (0, 200));
            assert!((0..CAPACITY).all(|i| list.get(i).is_none()));
        });
    }

    struct Observer {
        last: u32,
        calls: usize,
        notices: usize,
        mutate: bool,
    }
    impl Dispatch for Observer {
        fn send(
            &mut self,
            r: Records<'_>,
            a: Actor,
            handler: u32,
            event: Event,
            limits: Option<&mut Limits>,
        ) {
            self.calls += 1;
            self.last = a.key();
            match event.method {
                TICK => {
                    assert_eq!((event.argument, event.extra), (8, 0));
                    if a.key() == A {
                        assert_eq!(handler, PATROL);
                        let limits = limits.unwrap();
                        assert_eq!(*limits, Limits { x: 0, z: 1 });
                        limits.x = 2;
                        r.set_u32(super::super::DELTA, 11);
                        r.active().set_count(3);
                        r.active().set(1, Actor::at(C));
                        r.set_u32(C + 4, FIELD);
                    } else {
                        assert_eq!((a.key(), handler), (C, FIELD));
                        assert_eq!(limits.copied(), Some(Limits { x: 2, z: 1 }));
                    }
                }
                DEATH => assert!(a.health(r) < 0),
                NEAREST => {
                    assert!(limits.is_none());
                    r.active().set_count(0);
                    r.set_u32(a.key() + 136, 42);
                }
                _ => unreachable!(),
            }
        }
        fn injury(&mut self, r: Records<'_>, a: Actor, channels: u16) {
            self.notices += 1;
            assert_eq!(a.flags(r) & INJURY_PENDING, 0);
            assert_eq!(channels, u16::from(r.u8(a.key() + 25) >> 4) * 2);
            if self.mutate {
                a.set_flags(r, a.flags(r) | INJURY_PENDING);
                r.active().set_count(2);
            }
        }
    }

    fn setup(r: Records<'_>) -> Observer {
        r.active().set_count(2);
        for (i, key) in [A, B, C].into_iter().enumerate() {
            r.active().set(i as u32, Actor::at(key));
            r.set_u32(key + 8, i as u32 + 1);
            r.set_u32(key + 136, 1);
        }
        r.set_u32(A + 4, PATROL);
        Observer {
            last: 0,
            calls: 0,
            notices: 0,
            mutate: false,
        }
    }

    #[test]
    fn freeze_count_but_reload_slots_and_share_release_limits() {
        fixture(0x500000, 0x20000, |r| {
            let mut observer = setup(r);
            r.set_u32(super::super::DELTA, 8);
            broadcast(r, &mut observer, Event::tick(r.u32(super::super::DELTA)));
            assert_eq!(r.u32(super::super::DELTA), 11);
            assert_eq!((observer.calls, observer.last), (2, C));
            let mut limits = Limits::default();
            limits.before(PATROL);
            assert!(limits.before(FLIGHT).is_none());
            assert_eq!(limits.before(FIELD).copied(), Some(Limits { x: 3, z: 1 }));
            assert_eq!(
                limits.before(ANIMATED).copied(),
                Some(Limits { x: 3, z: 1 })
            );
        });
    }

    #[test]
    fn consume_contact_after_call_and_skip_nonpositive_ids() {
        fixture(0x500000, 65536, |r| {
            let mut host = setup(r);
            r.active().set_count(3);
            r.set_u32(B + 8, u32::MAX);
            notify_nearest(r, &mut host);
            assert_eq!((host.calls, host.last), (2, C));
            for a in [A, C] {
                assert_eq!(r.u32(a + 136), 0);
                assert_eq!(r.u16(a + 144), 0x7f00);
            }
            assert_eq!(r.u32(B + 136), 1);
        });
    }

    #[test]
    fn clear_injury_before_effects_but_keep_it_on_death() {
        fixture(0x500000, 65536, |r| {
            let mut host = setup(r);
            r.active().set_count(1);
            for hp in 0..=u16::MAX {
                r.set_u16(A + 28, hp);
                r.set_u8(A + 25, hp as u8);
                r.set_u32(A + 36, 0xdeadffff);
                health(r, &mut host);
                assert_eq!(
                    r.u32(A + 36),
                    if hp > 32767 { 0xdeadffff } else { 0xdeadbfff }
                );
            }
            assert_eq!((host.calls, host.notices), (32768, 32768));
            r.set_u16(A + 28, 0);
            r.set_u32(B + 36, INJURY_PENDING);
            host.mutate = true;
            health(r, &mut host);
            assert_eq!(host.notices, 32770);
            assert_eq!(r.u32(A + 36), 0xdeadffff);
            assert_eq!(r.u32(B + 36), INJURY_PENDING);
        });
    }

    #[test]
    fn palette_reflects_every_512_clock_units() {
        fixture(0x500000, 0x20000, |r| {
            for tick in 0..1024 {
                r.set_u32(CLOCK, tick);
                palette(r);
                let n = (tick % 512) / 8;
                let level = (if n < 32 { n + 8 } else { 71 - n }).min(31);
                assert_eq!(r.u32(0x50e3c4), level * 0x800);
                assert_eq!(r.u32(0x50e3c8), (level * 65536 + (level / 2) * 257) * 2048);
                assert_eq!(r.u32(0x50e3cc), level * 0x80000);
            }
        });
    }
}
