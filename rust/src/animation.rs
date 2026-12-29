//! Actor animation advances on the simulation clock. A clip can deliver
//! several events in one turn, change its successor and resize the actor's
//! contact volume before the next collision pass.
use crate::{
    actors::{Actor, messages},
    random,
    records::Records,
};

// The pose renderer still reads the frame directly from the live track.
const CURRENT: u32 = 4;
const BUDGET: u32 = 8;
const FRAME: u32 = 12;
const END: u32 = 14;
const DIRECTION: u32 = 16;
const INDEX: u32 = 17;
const HEADER: u32 = 18;
const FLAGS: u32 = 19;
const INITIAL: u8 = 1;
const HOLD: u8 = 2;

#[derive(Clone, Copy)]
pub struct Playback(pub u32);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Start {
    Reverse,
    Forward,
    Follow,
}

impl Start {
    #[cfg(any(test, feature = "module-tests"))]
    pub fn from_request(request: u32) -> Self {
        match request as i32 {
            2 => Self::Follow,
            1.. => Self::Forward,
            _ => Self::Reverse,
        }
    }
}

// Descriptor layout in the mission model. The two alternate successors
// share the gap between the endpoints and the event word.
#[derive(Clone, Copy)]
struct Clip(u32);
const KIND: u32 = 1;
const END_MODE: u32 = 2;
const OPTIONS: u32 = 3;
const FIRST: u32 = 4;
const LAST: u32 = 6;
const EVENT: u32 = 10;
const PERIOD: u32 = 12;
const CLIP_BYTES: u32 = 16;
const JITTER: u8 = 0x20;
const RANDOM_NEXT: u8 = 0x40;

impl Clip {
    fn first(self, r: Records<'_>) -> i16 {
        r.u16(self.0 + FIRST) as i16
    }

    fn last(self, r: Records<'_>) -> i16 {
        r.u16(self.0 + LAST) as i16
    }

    fn opposite(self, r: Records<'_>, end: i16) -> i16 {
        self.first(r).wrapping_add(self.last(r)).wrapping_sub(end)
    }

    fn successor(self, r: Records<'_>, selector: u32) -> u8 {
        r.u8(self.0
            + match selector {
                0 => 0,
                1 => 8,
                _ => 9,
            })
    }
}

fn choose(draw: u32) -> u32 {
    match draw & 63 {
        0..=21 => 0,
        22..=42 => 1,
        _ => 2,
    }
}

fn jitter(increment: u32, draw: u32) -> u32 {
    let factor = 128 - (draw & 255) as i32;
    increment.wrapping_add_signed(factor.wrapping_mul(increment as i32) >> 9)
}

fn sample(first: i16, last: i16, phase: u32) -> i16 {
    let span = i32::from(last) - i32::from(first);
    first.wrapping_add((span.wrapping_mul(phase as i32) >> 16) as i16)
}

/// Packed for the script and weapon consumers. Bit zero signals an
/// endpoint. Bits 1 to 30 store up to five six-bit commands in time order.
#[derive(Default)]
struct Events {
    packet: u32,
    count: u8,
}

impl Events {
    fn visit(&mut self, event: u16, frame: i16) {
        if event != 0 && self.count < 5 && event & 1023 == frame as u16 {
            // A matching command of zero still occupies its slot.
            self.packet |= u32::from(event >> 10) << (1 + self.count * 6);
            self.count += 1;
        }
    }
}

impl Playback {
    pub fn start(self, r: Records<'_>, index: u32, start: Start, flags: u8) -> u32 {
        let table = r.u32(self.0);
        if table == 0 {
            return 0;
        }
        let clip = Clip(table + CLIP_BYTES * index);
        r.set_u8(self.0 + INDEX, index as u8);
        r.set_u32(self.0 + CURRENT, clip.0);
        if start != Start::Follow {
            r.set_u32(self.0 + BUDGET, 0);
        }
        // Reverse playback also starts on the first frame. The direction
        // changes again for a descriptor with descending frame numbers.
        let first = clip.first(r);
        let last = clip.last(r);
        let forward = start != Start::Reverse;
        let direction: i8 = if forward == (first <= last) { 1 } else { -1 };
        r.set_u8(self.0 + DIRECTION, direction as u8);
        r.set_u16(self.0 + END, if forward { last } else { first } as u16);
        r.set_u16(self.0 + FRAME, first as u16);
        r.set_u8(self.0 + FLAGS, r.u8(self.0 + FLAGS) | flags);
        clip.0
    }

    pub fn initialize(self, r: Records<'_>, header: u32, start: Start, index: u32) {
        r.set_u32(self.0, if header == 0 { 0 } else { header + 4 });
        if header != 0 {
            r.set_u8(self.0 + HEADER, r.u8(header));
            self.start(r, index, start, 0);
            r.set_u32(self.0 + BUDGET, 0);
            r.set_u8(self.0 + FLAGS, 0);
        }
    }

    fn commands(self, r: Records<'_>, actor: Actor) {
        messages::consume(r, actor, |message| {
            match message.command {
                0x32 => {
                    self.start(r, message.value(r).into(), Start::Forward, 0);
                }
                0x33 | 0x34 => {
                    let flags = r.u8(self.0 + FLAGS);
                    r.set_u8(
                        self.0 + FLAGS,
                        if message.command == 0x34 {
                            flags | HOLD
                        } else {
                            flags & !HOLD
                        },
                    );
                    r.set_u16(self.0 + FRAME, message.value(r).into());
                }
                _ => return false,
            }
            true
        });
    }

    pub fn step(
        self,
        r: Records<'_>,
        actor: Option<Actor>,
        mut elapsed: u32,
        mut selector: u32,
    ) -> u32 {
        if r.u32(self.0) == 0 {
            return 0;
        }
        if let Some(actor) = actor {
            self.commands(r, actor);
        }
        if r.u8(self.0 + FLAGS) & HOLD != 0 {
            return 0;
        }

        let mut events = Events::default();
        loop {
            let clip = Clip(r.u32(self.0 + CURRENT));
            let flags = r.u8(self.0 + FLAGS);
            let event = r.u16(clip.0 + EVENT);
            let frame = r.u16(self.0 + FRAME) as i16;
            if flags & INITIAL != 0 {
                r.set_u8(self.0 + FLAGS, flags & !INITIAL);
                events.visit(event, frame);
            }
            match r.u8(clip.0 + KIND) {
                0 => {
                    events.visit(event, frame);
                    return events.packet;
                }
                3 => {
                    let frame = sample(clip.first(r), clip.last(r), elapsed);
                    r.set_u16(self.0 + FRAME, frame as u16);
                    return events.packet;
                }
                _ => {}
            }
            // The order matters even on a stationary track. A successor
            // gets the remaining budget but never a second copy of elapsed.
            let options = r.u8(clip.0 + OPTIONS);
            if options & RANDOM_NEXT != 0 {
                selector = choose(random::primary());
            }
            if r.u8(self.0 + DIRECTION) == 0 {
                return events.packet;
            }
            if options & JITTER != 0 {
                elapsed = jitter(elapsed, random::primary());
            }
            let budget = r.u32(self.0 + BUDGET).wrapping_add(elapsed);
            r.set_u32(self.0 + BUDGET, budget);
            elapsed = 0;
            if let Some(next) = self.advance(r, clip, budget, selector, &mut events) {
                self.start(r, next.into(), Start::Follow, INITIAL);
            } else {
                return events.packet;
            }
        }
    }

    fn advance(
        self,
        r: Records<'_>,
        clip: Clip,
        mut budget: u32,
        selector: u32,
        events: &mut Events,
    ) -> Option<u8> {
        let period = r.u32(clip.0 + PERIOD);
        let event = r.u16(clip.0 + EVENT);
        let mode = r.u8(clip.0 + END_MODE);
        // Equality belongs to the next tick. A zero period in a damaged
        // descriptor must never lock the simulation in this loop.
        while period != 0 && (budget as i32) > period as i32 {
            budget = budget.wrapping_sub(period);
            let direction = r.u8(self.0 + DIRECTION) as i8;
            let frame = (r.u16(self.0 + FRAME) as i16).wrapping_add(direction.into());
            r.set_u16(self.0 + FRAME, frame as u16);
            r.set_u32(self.0 + BUDGET, budget);
            events.visit(event, frame);
            let end = r.u16(self.0 + END) as i16;
            // Do the comparison before narrowing the endpoint plus one.
            let past = i32::from(frame) == i32::from(end) + i32::from(direction);
            match mode {
                0 if past => {
                    events.packet |= 1;
                    let next = clip.successor(r, selector);
                    if next != r.u8(self.0 + INDEX) {
                        return Some(next);
                    }
                    let restart = clip.opposite(r, end);
                    r.set_u16(self.0 + FRAME, restart as u16);
                    events.visit(event, restart);
                }
                1 if frame == end => {
                    r.set_u8(self.0 + DIRECTION, direction.wrapping_neg() as u8);
                    r.set_u16(self.0 + END, clip.opposite(r, end) as u16);
                }
                2 if past => {
                    r.set_u16(self.0 + FRAME, end as u16);
                    events.visit(event, end);
                    events.packet |= 1;
                }
                _ => {}
            }
        }
        None
    }
}

/// Animated parts can become taller or wider as the visible pose changes.
pub fn bounds(r: Records<'_>, shape: u32, frame: u32) {
    crate::contacts::Shape::at(shape).set_frame(r, frame);
}

#[cfg(test)]
mod tests;
