//! Commands that every simulated actor understands. Unknown bytes stay
//! in order for the class-specific update. Retirement is only a request
//! during this pass. The rest of the same inbox is still eligible.
use super::{
    Actor, Records,
    active::{Extent, participants},
    messages,
};
use crate::actors::fields;

const GUARD: u32 = 0x01000080;

const HIDDEN: u32 = 32;
use super::storage::{CHANNEL_ACTIVE, RETIRING, SILENT};

pub trait Events {
    fn impact(&mut self, r: Records<'_>, handler: u32, actor: Actor, amount: u16);
    fn retire(&mut self, r: Records<'_>, actor: Actor);
    fn stop(&mut self, voice: i8);
    fn effect(&mut self, r: Records<'_>, actor: Actor, id: u8, start: bool);
}

#[derive(Clone, Copy)]
enum Visual {
    TextureRow(u8),
    Visible(bool),
}

impl Visual {
    fn write(self, r: Records<'_>, actor: Actor) {
        match self {
            Self::TextureRow(row) => r.set_u16(actor.key() + fields::U_SHIFT, u16::from(row) << 8),
            Self::Visible(value) => toggle(r, actor, HIDDEN, !value),
        }
    }

    fn apply(self, r: Records<'_>, actor: Actor) {
        self.write(r, actor);
        // Texture and visibility follow the player's proxy as well as a
        // carrier or squad. Each squad slot is physical, including holes.
        let mut offset = match actor.class(r) {
            1 => 220,
            20 | 28 => 344,
            _ => return,
        };
        for index in 0..4 {
            if let Some(part) = Actor::at(r.u32(actor.key() + offset)) {
                self.write(r, part);
            }
            if actor.class(r) != 28 {
                break;
            }
            offset = 344 + 4 * (index + 1);
        }
    }
}

fn toggle(r: Records<'_>, actor: Actor, mask: u32, enabled: bool) {
    let flags = actor.flags(r);
    actor.set_flags(r, if enabled { flags | mask } else { flags & !mask });
}

fn health_in_hundreds(r: Records<'_>, actor: Actor, value: u8) {
    // Unlike the visual commands, health takes the original class once.
    // It never follows a player's proxy.
    let count = match actor.class(r) {
        20 => 1,
        28 => 4,
        _ => 0,
    };
    let health = 100 * u16::from(value);
    r.set_u16(actor.key() + fields::HEALTH, health);
    for index in 0..count {
        if let Some(part) = Actor::at(r.u32(actor.key() + 344 + 4 * index)) {
            r.set_u16(part.key() + fields::HEALTH, health);
        }
    }
}

fn damage(r: Records<'_>, actor: Actor, events: &mut impl Events, value: u8) {
    toggle(r, actor, GUARD, false);
    // Zero and one both mean "more than current health". The impact
    // service consumes a signed halfword, so 32767 + 1 gives no hit.
    let amount = if value > 1 {
        i16::from(value)
    } else {
        actor.health(r).wrapping_add(1)
    };
    if amount > 0 {
        events.impact(r, actor.handler(r), actor, amount as u16);
    }
}

fn channel(r: Records<'_>, actor: Actor, events: &mut impl Events, value: u8) {
    if actor.flags(r) & CHANNEL_ACTIVE != 0 {
        events.stop(r.u8(actor.key() + fields::VOICE) as i8);
        toggle(r, actor, CHANNEL_ACTIVE, false);
    }
    r.set_u8(actor.key() + fields::CHANNEL, value);
}

/// Script opcode numbers belong to the mission format. Keep the decoding
/// and its effect together, with no second list of supported opcodes.
fn apply(
    r: Records<'_>,
    actor: Actor,
    events: &mut impl Events,
    message: messages::Incoming,
) -> bool {
    let v = message.value(r);
    match message.command {
        56 => health_in_hundreds(r, actor, v),
        57 => channel(r, actor, events, v),
        58 => r.set_u16(actor.key() + fields::CONTACT_DAMAGE, v.into()),
        59 => toggle(r, actor, 4, v == 0),
        60 => damage(r, actor, events, v),
        61 => {
            let flags = RETIRING | if v == 1 { SILENT } else { 0 };
            actor.set_flags(r, actor.flags(r) | flags);
            events.retire(r, actor);
        }
        62 => r.set_u8(actor.key() + fields::MARKER, v),
        63 => toggle(r, actor, GUARD, v != 0),
        64 => toggle(r, actor, 1 << 17, v != 0),
        65 => r.set_u16(actor.key() + fields::HEALTH, v.into()),
        66 => r.set_u8(actor.key() + fields::GROUP, v),
        67 => r.set_u8(actor.key() + fields::TEAM, v),
        68 => Visual::TextureRow(v).apply(r, actor),
        69 => Visual::Visible(v != 0).apply(r, actor),
        100 | 101 => events.effect(r, actor, v, message.command == 100),
        _ => return false,
    }
    true
}

pub fn process(r: Records<'_>, events: &mut impl Events) {
    for actor in participants(r, Extent::Live) {
        messages::consume(r, actor, |message| apply(r, actor, events, message));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    const A: u32 = 0x500100;
    const B: u32 = 0x500300;
    struct Probe<'a> {
        r: Records<'a>,
        hit: u16,
        voice: i8,
    }
    impl Events for Probe<'_> {
        fn impact(&mut self, r: Records<'_>, kind: u32, actor: Actor, amount: u16) {
            assert_eq!(kind, 77);
            assert_eq!(actor.flags(r) & GUARD, 0);
            self.hit = amount;
        }
        fn retire(&mut self, _: Records<'_>, actor: Actor) {
            self.r.set_u32(actor.key() + 8, 0);
            self.r.set_u16(actor.key() + 16, 0x0542); // Replace a future command.
            self.r.active().set_count(2);
            self.r.active().set(1, Actor::at(B));
        }
        fn stop(&mut self, voice: i8) {
            self.voice = voice;
            self.r.set_u32(A + 36, CHANNEL_ACTIVE | 128);
        }
        fn effect(&mut self, _: Records<'_>, _: Actor, _: u8, _: bool) {
            panic!("unexpected effect")
        }
    }

    #[test]
    fn use_the_live_inbox_after_retirement_and_follow_growing_roster() {
        fixture(0x500000, 0x10000, |r| {
            let mut probe = Probe {
                r,
                hit: 0,
                voice: 0,
            };
            r.active().set_count(1);
            r.active().set(0, Actor::at(A));
            r.set_u32(A + 8, 1);
            r.set_u32(B + 8, 2);
            r.set_u16(A + 12, 0x0747); // Class-specific.
            r.set_u16(A + 14, 0x013d);
            r.set_u16(A + 16, 0x0164);
            r.set_u16(A + 18, 0x0743);
            r.set_u16(B + 12, 0x1341);
            process(r, &mut probe);
            assert_eq!(r.u32(A + 8), 0);
            assert_eq!(r.u32(A + 36), RETIRING | SILENT);
            assert_eq!(r.u8(A + 23), 5);
            assert_eq!(r.u8(A + 24), 7);
            assert_eq!(r.u16(A + 12), 0x0747);
            assert_eq!(r.u16(A + 18), 0x0700);
            assert_eq!(r.u16(B + 28), 19);
        });
    }

    #[test]
    fn damage_and_audio_observe_callbacks_and_signed_limits() {
        fixture(0x500000, 0x10000, |r| {
            let a = Actor::at(A).unwrap();
            let mut probe = Probe {
                r,
                hit: 0,
                voice: 0,
            };
            r.set_u32(A + 4, 77);
            for raw in 0..=u16::MAX {
                r.set_u16(A + 28, raw);
                for value in [0u8, 1, 2, 255] {
                    a.set_flags(r, GUARD);
                    probe.hit = 0;
                    damage(r, a, &mut probe, value);
                    let wanted = if value > 1 {
                        value.into()
                    } else if raw >= 32767 {
                        0
                    } else {
                        raw + 1
                    };
                    assert_eq!(probe.hit, wanted);
                    assert_eq!(a.flags(r), 0);
                }
            }
            a.set_flags(r, CHANNEL_ACTIVE);
            r.set_u8(A + 34, 250);
            channel(r, a, &mut probe, 7);
            assert_eq!((probe.voice, a.flags(r), r.u8(A + 33)), (-6, 128, 7));
        });
    }

    #[test]
    fn texture_and_visibility_follow_the_proxy_but_health_does_not() {
        fixture(0x500000, 0x10000, |r| {
            let a = Actor::at(A).unwrap();
            r.set_u8(A + 22, 1);
            r.set_u32(A + 220, B);
            health_in_hundreds(r, a, 3);
            Visual::TextureRow(7).apply(r, a);
            Visual::Visible(false).apply(r, a);
            assert_eq!(r.u16(B + 28), 0);
            assert_eq!(r.u16(A + 28), 300);
            for key in [A, B] {
                assert_eq!(r.u16(key + 146), 0x0700);
                assert_eq!(r.u32(key + 36), HIDDEN);
            }
        });
    }
}
