//! Damage is applied in two passes. Read the packet again if a script
//! runs between the common hit and the hit on the player.
#[cfg(feature = "module-tests")]
use super::enter;
use super::{Actor, Call, Host, Records};
use crate::actors::messages::Method;
#[cfg(feature = "module-tests")]
use crate::damage::area::Pattern;
use crate::damage::{self, Contact, Effects, Packet, Recipient, area::Blast};
use crate::geometry::Vec3;
use core::mem::{align_of, offset_of, size_of};
#[cfg(not(feature = "module-tests"))]
use core::ptr;

const _: () = {
    assert!(size_of::<Packet>() == 12 && align_of::<Packet>() == 4);
    assert!(offset_of!(Packet, id) == 0 && offset_of!(Packet, source) == 4);
    assert!(offset_of!(Packet, amount) == 8 && offset_of!(Packet, flags) == 10);
};

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_start_impact_effect(actor: u32);
}

impl Effects for Host {
    fn protected(&mut self, r: Records<'_>, actor: Actor, target: Recipient) -> bool {
        crate::developer_ffi::protected(r, actor, target)
    }

    fn injury(&mut self, r: Records<'_>, actor: Actor, previous: i16) {
        super::vitals::injury(r, actor, previous.into());
    }

    fn script(&mut self, r: Records<'_>, actor: Actor, program: u32, dead: bool, number: u32) {
        crate::scripts_ffi::run(r, program, dead.into(), number, actor.key());
    }

    fn shake(&mut self, r: Records<'_>, actor: Actor, strength: u32) {
        #[cfg(feature = "module-tests")]
        if let Some(callback) = crate::module_tests::camera::hooks().shake {
            return callback(actor.key(), strength);
        }
        crate::camera::shake(r, actor, strength as i32);
    }

    fn impact(&mut self, actor: Actor) {
        // SAFETY: the active player owns the newly written effect timer.
        #[cfg(not(feature = "module-tests"))]
        unsafe {
            crate::weapons_ffi::fc_request_effect(actor.key(), 0xcd, ptr::null(), 1, 0);
        }
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_start_impact_effect(actor.key())
        }
    }
}

pub(super) fn receive(r: Records<'_>, message: Call, target: Recipient) -> u32 {
    let actor = Actor::at(message.actor).expect("damage recipient");
    if message.kind() == Method::Packet {
        let Some(read) = message.packet_reader() else {
            return 0;
        };
        match target {
            Recipient::Ordinary => return damage::packet(r, &mut Host, actor, read),
            Recipient::Player => damage::player_packet(r, &mut Host, actor, read),
        }
    } else {
        let hit = if message.kind() == Method::Impact {
            let Some(impact) = message.impact() else {
                return 0;
            };
            Contact::Impact {
                source: Actor::at(impact.source),
                number: impact.id,
                amount: impact.amount as i16,
                kind: impact.kind,
            }
        } else {
            Contact::Actor(Actor::at(message.argument).expect("contact source"))
        };
        match target {
            Recipient::Ordinary => damage::contact(r, &mut Host, actor, hit),
            Recipient::Player => damage::player_contact(r, &mut Host, actor, hit),
        }
    }
    0
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_actor_hit(message: Call) -> u32 {
    // SAFETY: the actor handler forwards one live 9, 11 or 14 message.
    unsafe { enter(|r| receive(r, message, Recipient::Ordinary)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_player_contact(message: Call) {
    // SAFETY: the pilot or proxy handler resolved the current player key.
    unsafe {
        enter(|r| receive(r, message, Recipient::Player));
    }
}

pub fn landing(r: Records<'_>, player: Actor, amount: u16) {
    damage::player_contact(
        r,
        &mut Host,
        player,
        Contact::Impact {
            source: Some(player),
            number: player.number(r).into(),
            amount: amount as i16,
            kind: 1,
        },
    );
}

pub fn hit(r: Records<'_>, player: Actor, amount: i32, source: u32) {
    damage::player_hit(r, &mut Host, player, amount, source);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_player_hit(actor: u32, amount: u32, source: u32) {
    let player = Actor::at(actor).expect("player hit");
    // SAFETY: the player update supplies live records during this call.
    unsafe { enter(|r| hit(r, player, amount as i32, source)) }
}

pub(crate) fn send(r: Records<'_>, blast: Blast, origin: impl Fn() -> Vec3) {
    blast.send(r, origin, |actor, handler, packet| {
        Call::damage(actor.key(), packet).dispatch(handler);
    });
}

#[cfg(feature = "module-tests")]
fn blast(origin: *const Vec3, power: u32, radius: u32, source: u32, pattern: Pattern) {
    let blast = Blast {
        power,
        radius: radius as i32,
        source: Actor::at(source),
        pattern,
    };
    // SAFETY: the host keeps the three aligned origin words alive for
    // this pass. A hit can mutate the origin before the next recipient.
    unsafe {
        enter(|r| send(r, blast, || origin.read_volatile()));
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_ring_damage(
    origin: *const Vec3,
    power: u32,
    radius: u32,
    inner: u32,
    source: u32,
    planes: u8,
) {
    blast(
        origin,
        power,
        radius,
        source,
        Pattern::Ring { inner, planes },
    );
}
