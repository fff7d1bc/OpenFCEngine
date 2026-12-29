//! A carrier has one part. A squad publishes a signed span, including
//! empty slots. Damage, detachment and release observe live slot contents.
use super::{Actor, Records, handler, messages::Method};
use crate::actors::fields::{BANDS, CLASS, FLAGS, HEALTH};
use crate::weapons::cadence;

const PARTS: u32 = 344;
const COUNT: u32 = 115;
const CADENCE: u32 = 160;
const HINGE: u32 = 232;
const PARENT: u32 = 236;
const LINK: u32 = 180;
const EXTRA: u32 = 256;
const DETACHED: u8 = 1;
const HIDDEN: u8 = 32;
const HIT: u32 = 0x0200_0000;
use super::class::{CARRIER, SQUAD};
pub const LINK_BYTES: u32 = 184;
pub const PART_BYTES: u32 = 240;
pub const REMAINS_BYTES: u32 = 160;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Reply {
    Return(u32),
    Initialize,
    Animate,
    Forward(u32, u32),
    Common,
}

/// An authored class 11 model and the child of an aiming component
/// share this method. A linked child ignores packets and forwards impacts.
pub fn model(r: Records<'_>, actor: u32, method: Method, argument: u32) -> Reply {
    match method {
        Method::Size => Reply::Return(LINK_BYTES),
        Method::Init => Reply::Initialize,
        Method::Query => {
            let parent = r.u32(actor + LINK);
            let unrelated =
                parent != argument && (parent == 0 || r.u32(parent + EXTRA) != argument);
            Reply::Return(unrelated.into())
        }
        Method::Tick => {
            if r.u32(r.u32(actor + 40) + 16) != 0 {
                Reply::Animate
            } else {
                Reply::Return(0)
            }
        }
        Method::Packet | Method::Contact | Method::Impact => {
            let parent = r.u32(actor + LINK);
            if parent == 0 {
                Reply::Common
            } else if method == Method::Packet {
                Reply::Return(0)
            } else {
                Reply::Forward(handler::AIMING, parent)
            }
        }
        _ => Reply::Common,
    }
}

fn span(r: Records<'_>, actor: u32) -> i32 {
    i32::from(r.u8(actor + COUNT) as i8)
}

fn unlink(r: Records<'_>, part: u32) {
    let owner = r.u32(part + PARENT);
    if r.u8(owner + CLASS) != SQUAD {
        r.set_u32(owner + PARTS, 0);
    } else if r.u32(owner + 8) != 0 {
        for i in 0..span(r, owner) {
            let slot = owner + PARTS + 4 * i as u32;
            if r.u32(slot) == part {
                r.set_u32(slot, 0);
                break;
            }
        }
    }
}

pub fn child(r: Records<'_>, part: u32, method: Method, argument: u32) -> Reply {
    match method {
        Method::Size => Reply::Return(PART_BYTES),
        Method::Init => Reply::Initialize,
        Method::Query => Reply::Return((r.u32(part + PARENT) != argument).into()),
        Method::Draw | Method::Tick => Reply::Return(0),
        Method::Release => {
            unlink(r, part);
            // Clearing the slot can change either the flag or the parent.
            if r.u8(part + HINGE) & DETACHED == 0 {
                r.set_u16(r.u32(part + PARENT) + HEALTH, u16::MAX);
            }
            Reply::Common
        }
        Method::Packet | Method::Contact | Method::Impact if r.u8(part + HINGE) & DETACHED == 0 => {
            if method == Method::Packet {
                return Reply::Return(0);
            }
            let owner = r.u32(part + PARENT);
            match r.u8(owner + CLASS) {
                CARRIER => Reply::Forward(handler::CARRIER, owner),
                SQUAD => Reply::Forward(handler::SQUAD, owner),
                _ => Reply::Return(0),
            }
        }
        _ => Reply::Common,
    }
}

pub trait Events {
    fn animated(&self) -> u32;
    fn definition(&self) -> u32;
    fn references(&self) -> u32;
    fn create(&self, definition: u32, index: u32, model: u32, squad: bool) -> u32;
    fn queue(&self, part: u32);
    fn draw(&self, actor: u32);
    fn step(&self, part: u32);
    fn injury(&self, part: u32, previous: i16);
    fn retire(&self, part: Actor);
}

#[derive(Clone, Copy, Eq, PartialEq)]
pub enum Owner {
    Carrier,
    Squad,
}

impl Owner {
    /// Visit the live assembly in draw order. A draw can change a later slot.
    pub(crate) fn models(self, r: Records<'_>, actor: u32, mut draw: impl FnMut(u32)) {
        if r.u8(actor + FLAGS) & HIDDEN != 0 {
            return;
        }
        draw(actor);
        if self == Self::Carrier {
            let part = r.u32(actor + PARTS);
            if part != 0 {
                draw(part);
            }
        } else {
            visit(r, actor, |_, part| draw(part.key()));
        }
    }

    fn initialize(self, r: Records<'_>, actor: u32, host: &impl Events) {
        host.animated();
        let definition = host.definition();
        let squad = self == Self::Squad;
        for i in 0..if squad { 4 } else { 1 } {
            let slot = actor + PARTS + 4 * i;
            let model = || r.u32(host.references() + 32 + 8 * i);
            if squad && model() == 0 {
                r.set_u32(slot, 0);
                continue;
            }
            // The first squad part inherits its initial weapon. Each
            // subsequent armed socket replaces the owner's cadence first.
            if i != 0 && r.u8(definition + 76 + i) & 4 == 0 {
                cadence::initialize(r, definition + 68 + 16 * i, actor + CADENCE);
            }
            let part = host.create(definition, i, model(), squad);
            r.set_u32(slot, part);
            if !squad {
                r.set_u32(actor + CADENCE, 0);
            }
            r.set_u32(part + FLAGS, r.u32(part + FLAGS) | 16);
        }
        if squad {
            r.set_u8(actor + COUNT, 4);
            r.set_u32(actor + CADENCE, 0);
        } else {
            host.queue(r.u32(actor + PARTS));
        }
    }

    pub fn handle(self, r: Records<'_>, actor: u32, method: Method, host: &impl Events) -> u32 {
        let slot = actor + PARTS;
        match method {
            Method::Size => return if self == Self::Squad { 360 } else { 348 },
            Method::Init => self.initialize(r, actor, host),
            Method::Draw => self.models(r, actor, |key| host.draw(key)),
            Method::Release => {
                if self == Self::Carrier {
                    let part = r.u32(slot);
                    if part != 0 {
                        r.set_u16(part + HEALTH, u16::MAX);
                    }
                } else {
                    visit(r, actor, |slot, part| {
                        if part.id(r) != 0 {
                            host.retire(part);
                        }
                        // A retirement callback can have replaced this link.
                        r.set_u32(slot, 0);
                    });
                }
                return host.animated();
            }
            Method::Tick | Method::Packet | Method::Contact | Method::Impact => {
                host.animated();
                if self == Self::Carrier {
                    let part = r.u32(slot);
                    if part != 0 {
                        if method == Method::Tick {
                            r.set_u16(part + HEALTH, r.u16(actor + HEALTH));
                            host.step(r.u32(slot));
                        } else {
                            share(r, actor, slot, part, host);
                        }
                    }
                } else {
                    // A detached part still steps. The subsequent health
                    // pass starts again from slot zero and skips it.
                    if method == Method::Tick {
                        visit(r, actor, |_, part| host.step(part.key()));
                    }
                    visit(r, actor, |slot, part| {
                        if r.u8(part.key() + HINGE) & DETACHED == 0 {
                            share(r, actor, slot, part.key(), host);
                        }
                    });
                }
            }
            _ => return host.animated(),
        }
        0
    }
}

fn visit(r: Records<'_>, actor: u32, mut act: impl FnMut(u32, Actor)) {
    let mut i = 0;
    while i < span(r, actor) {
        let slot = actor + PARTS + 4 * i as u32;
        if let Some(part) = Actor::at(r.u32(slot)) {
            act(slot, part);
        }
        i += 1;
    }
}

fn share(r: Records<'_>, actor: u32, slot: u32, part: u32, host: &impl Events) {
    let hit = r.u32(actor + FLAGS) & HIT;
    r.set_u32(part + FLAGS, (r.u32(part + FLAGS) & !HIT) | hit);
    let part = r.u32(slot);
    let check =
        crate::effects::groups::Group::automatic(r.u8(part + BANDS), r.u32(part + FLAGS)).is_some();
    let previous = check.then(|| r.u16(part + HEALTH) as i16);
    r.set_u16(part + HEALTH, r.u16(actor + HEALTH));
    if let Some(previous) = previous {
        host.injury(r.u32(slot), previous);
    }
}

#[cfg(test)]
mod tests;
