//! Class 5 shares this body with attached owners. Only class 5 can play
//! a terminal clip. Other classes store a child reference in those bytes.
use super::*;
use crate::{actors::messages, weapons::cadence};

pub const SIZE: u32 = 348;
pub const WEAPON: u32 = 160;
pub const CLOCK: u32 = 200;
const LAST_CLIP: u32 = 344;
const COLOR: u32 = 345;
const PLATFORM: u32 = 0x4000;
const PLAYING: u8 = 1;
const DONE: u8 = 2;

pub trait Events {
    fn start(&self, config: u32, graph: u32);
    fn pose(&self);
    fn register(&self);
    fn unregister(&self);
    fn initialize(&self, table: u32, clip: u8);
    fn select(&self, clip: u8);
    fn step(&self, elapsed: u32) -> u32;
    fn bounds(&self, frame: i16);
    fn impact(&self, selector: u8, mask: u8);
    fn cadence(&self, elapsed: u32);
    fn drive(&self, elapsed: u32) -> u32;
}

pub struct Body<'a, H> {
    pub actor: Actor,
    pub r: Records<'a>,
    pub host: H,
}

fn finished(kind: u8, events: u32) -> bool {
    kind == class::ANIMATED && matches!(events, 6 | 7)
}

pub(crate) fn draw_groups(r: Records<'_>, actor: Actor) -> Option<u8> {
    (actor.class(r) == class::ANIMATED && r.u32(r.u32(actor.shape().key()) + 16) != 0)
        .then(|| r.u8(actor.key() + COLOR))
}

impl<H: Events> Body<'_, H> {
    fn table(&self) -> u32 {
        self.r.u32(self.r.u32(self.actor.shape().key()) + 16)
    }

    fn platform(&self) -> bool {
        self.r.u32(self.actor.key() + ROUTE + FLAGS) & PLATFORM != 0
    }

    pub fn initialize(&self, definition: u32, references: impl FnOnce() -> u32) {
        let (r, a) = (self.r, self.actor.key());
        cadence::initialize(r, definition + 36, a + WEAPON);
        self.host.start(definition + 52, r.u32(references() + 24));
        self.host.pose();
        let model = r.u32(a + 40);
        // Even a derived body clears this byte before installing its first part.
        r.set_u8(a + TERMINAL, 0);
        if r.u32(model + 16) != 0 {
            let clip = if self.actor.class(r) == class::ANIMATED {
                r.set_u8(a + LAST_CLIP, r.u8(definition + 74));
                r.set_u8(a + COLOR, r.u8(definition + 73) | 1);
                r.u8(definition + 72)
            } else {
                0
            };
            self.host.initialize(r.u32(model + 16), clip);
        }
        self.actor.shape().refresh_center(r);
        if self.platform() {
            self.host.register();
        }
    }

    pub fn groups(&self) -> Option<u8> {
        draw_groups(self.r, self.actor)
    }

    pub fn yaw(&self) -> i32 {
        half(self.r, self.actor.key() + ROUTE + YAW)
    }

    pub fn goal(&self) -> i32 {
        half(self.r, self.actor.key() + ROUTE + 66)
    }

    /// Repeated death requests restore one health without replaying the
    /// terminal animation. A missing clip delegates before reading state.
    pub fn terminal(&self) -> bool {
        let (r, a) = (self.r, self.actor.key());
        if self.actor.class(r) != class::ANIMATED || self.table() == 0 {
            return false;
        }
        let clip = r.u8(a + LAST_CLIP);
        if clip == u8::MAX {
            return false;
        }
        match r.u8(a + TERMINAL) {
            PLAYING => r.set_u16(a + HEALTH, 1),
            0 => {
                let route = r.u32(a + ROUTE + FLAGS) | STOP;
                let flags = self.actor.flags(r) | 1;
                r.set_u16(a + HEALTH, 1);
                r.set_u8(a + TERMINAL, PLAYING);
                r.set_u32(a + ROUTE + FLAGS, route);
                self.actor.set_flags(r, flags);
                self.host.select(clip);
                let mask = self.actor.impact_channels(r);
                self.host.impact(self.actor.effect_selector(r), mask);
            }
            _ => return false,
        }
        true
    }

    fn commands(&self) {
        let (r, actor) = (self.r, self.actor);
        if actor.class(r) != class::ANIMATED || r.u8(actor.key() + TERMINAL) != PLAYING {
            return;
        }
        messages::consume(r, actor, |message| matches!(message.command, 50..=52));
    }

    fn frame(&self, mut elapsed: u32) -> bool {
        let (r, a) = (self.r, self.actor.key());
        if self.table() == 0 {
            return false;
        }
        let clip = r.u32(a + CLOCK + 4);
        if r.u8(clip + 1) != 1 {
            elapsed = elapsed.wrapping_mul(r.u32(a + SPEED));
        }
        self.commands();
        let packet = self.host.step(elapsed);
        self.host.bounds(r.u16(a + CLOCK + 12) as i16);
        // Both children run before the owner class and state are rechecked.
        if !finished(self.actor.class(r), packet) || r.u8(a + TERMINAL) != PLAYING {
            return false;
        }
        r.set_u16(a + HEALTH, u16::MAX);
        r.set_u8(a + TERMINAL, DONE);
        true
    }

    /// Finishing a terminal animation skips the rest of the tick and
    /// preserves both force-field limits from the previous actor.
    pub fn tick(&self, elapsed: u32) -> Option<u32> {
        if self.frame(elapsed) {
            return None;
        }
        if self.r.u32(self.actor.key() + WEAPON) != 0 {
            self.host.cadence(elapsed);
        }
        Some(self.host.drive(elapsed))
    }

    pub fn release(&self) {
        let r = self.r;
        let route = self.actor.key() + ROUTE;
        let index = half(r, route + CURRENT);
        if index >= 0 {
            let graph = r.u32(route);
            if index < half(r, graph + 2) {
                let tail = graph + 8 + 12 * index as u32;
                let byte = r.u8(tail);
                if byte & 15 != 0 {
                    r.set_u8(tail, byte - 1);
                }
            }
        }
        if self.platform() {
            self.host.unregister();
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{actors::active::Limits, records::fixture};
    use core::cell::Cell;
    const A: u32 = 0x10000;
    const MODEL: u32 = A + 512;

    #[test]
    fn only_a_single_terminal_event_on_class_five_can_end_playback() {
        for kind in 0..=u8::MAX {
            assert_eq!(finished(kind, 6), kind == class::ANIMATED);
            assert_eq!(finished(kind, 7), kind == class::ANIMATED);
        }
        for word in 0..=255 {
            assert_eq!(finished(class::ANIMATED, word), matches!(word, 6 | 7));
            assert!(!finished(class::ANIMATED, 0x100 | word));
            assert!(!finished(class::ANIMATED, 0x8000_0000 | word));
        }
        assert_eq!(Limits::vehicle(0).horizontal(17), [None, Some(17)]);
        assert_eq!(Limits::vehicle(2).horizontal(17), [None, None]);
    }

    struct Observer<'a> {
        r: Records<'a>,
        selects: Cell<u32>,
    }
    impl Events for Observer<'_> {
        fn start(&self, _: u32, _: u32) {}
        fn register(&self) {}
        fn unregister(&self) {}
        fn pose(&self) {}
        fn initialize(&self, _: u32, _: u8) {}
        fn select(&self, clip: u8) {
            assert_eq!(clip, 3);
            self.selects.set(self.selects.get() + 1);
            self.r.set_u8(A + 25, 32);
            self.r.set_u8(A + 32, 54);
        }
        fn impact(&self, selector: u8, mask: u8) {
            assert_eq!((selector, mask), (54, 4));
        }
        fn step(&self, elapsed: u32) -> u32 {
            assert_eq!(elapsed, 90);
            assert_eq!(self.r.u8(A + 12), 21);
            assert_eq!(self.r.u8(A + 14), 0);
            self.r.set_u16(A + CLOCK + 12, 0xfffe);
            6
        }
        fn bounds(&self, frame: i16) {
            assert_eq!(frame, -2);
            self.r.set_u8(A + TERMINAL, PLAYING);
        }
        fn cadence(&self, _: u32) {
            unreachable!()
        }
        fn drive(&self, _: u32) -> u32 {
            unreachable!()
        }
    }

    #[test]
    fn only_the_base_class_owns_the_group_byte_and_release_consumes_one_user() {
        fixture(A, 4096, |r| {
            assert_eq!(SIZE, 348);
            let body = Body {
                actor: Actor::at(A).unwrap(),
                r,
                host: Observer {
                    r,
                    selects: Cell::new(0),
                },
            };
            let graph = MODEL + 512;
            let definition = MODEL + 1024;
            r.set_u32(A + 40, MODEL);
            r.set_u32(MODEL + 16, MODEL);
            r.set_u32(MODEL + 52, MODEL + 64);
            r.set_u32(A + ROUTE, graph);
            r.set_u16(graph + 2, 1);
            r.set_u8(graph + 8, 0xa2);
            r.set_u16(A + ROUTE + 66, 0xffff);
            r.set_u16(A + ROUTE + YAW, 0xfffe);
            r.set_u16(definition + 36, 0xffff);
            r.set_u8(definition + 73, 4);
            for (class, groups) in [(class::ANIMATED, Some(5)), (20, None), (28, None)] {
                r.set_u8(A + 22, class);
                r.set_u8(A + COLOR, 7);
                r.set_u8(A + TERMINAL, PLAYING);
                body.initialize(definition, || definition);
                assert_eq!(r.u8(A + TERMINAL), 0);
                assert_eq!(body.groups(), groups);
                assert_eq!(r.u8(A + COLOR), groups.unwrap_or(7));
                assert_eq!(body.goal(), -1);
                assert_eq!(body.yaw(), -2);
                body.release();
            }
            assert_eq!(r.u8(graph + 8), 0xa0);
        });
    }

    #[test]
    fn a_repeated_death_waits_for_the_frame_and_never_reissues_effects() {
        fixture(A, 1024, |r| {
            let body = Body {
                actor: Actor::at(A).unwrap(),
                r,
                host: Observer {
                    r,
                    selects: Cell::new(0),
                },
            };
            r.set_u8(A + 22, class::ANIMATED);
            r.set_u32(A + 40, MODEL);
            r.set_u32(MODEL + 16, MODEL);
            r.set_u32(A + CLOCK + 4, MODEL + 64);
            r.set_u8(A + LAST_CLIP, 3);
            for state in 0..=u8::MAX {
                r.set_u8(A + TERMINAL, state);
                r.set_u16(A + HEALTH, u16::MAX);
                assert_eq!(body.terminal(), state <= 1);
                assert_eq!(body.actor.health(r), if state <= 1 { 1 } else { -1 });
            }
            assert_eq!(body.host.selects.get(), 1);
            r.set_u8(A + TERMINAL, PLAYING);
            for (slot, command) in [50, 51, 21, 52].into_iter().enumerate() {
                r.set_u8(A + 12 + slot as u32 * 2, command);
            }
            r.set_u32(A + SPEED, 9);
            assert_eq!(body.tick(10), None);
            assert_eq!(r.u8(A + TERMINAL), DONE);
            assert_eq!(body.actor.health(r), -1);
            assert!(!body.terminal());
        });
    }
}
