//! Class 26 keeps the delivery payload only during this method. Re-read
//! the attacker after common damage and publish the field limit last.
use super::{Actor, Call, Records, armed::Gun, enter};
use crate::{
    actors::{
        handler,
        messages::Method,
        patrol::{Events, Patrol},
        vehicle,
    },
    geometry::Vec3,
    weapons_ffi::fc_request_effect,
};
use core::ptr;

impl Events for Gun<'_> {
    fn drive(&self, elapsed: u32) {
        super::vehicle::drive(self.r, self.actor, elapsed);
    }
    fn pose(&self) {
        super::vehicle::pose(self.r, self.actor);
    }
    fn effect(&self, code: u8, direction: Option<Vec3>) {
        let mut placement = [0u32; 19];
        let data = if let Some(axis) = direction {
            placement[1..4].copy_from_slice(&axis.map(|x| x as u32));
            placement[16] = 50;
            placement[18] = 2 << 8;
            placement.as_ptr().cast()
        } else {
            ptr::null()
        };
        // SAFETY: a directed request reads its placement before returning.
        unsafe {
            fc_request_effect(self.actor.key(), code.into(), data, 0, 0);
        }
    }
    fn end(&self) {
        super::death::end(self.r, self.actor.key());
    }
}

fn patrol(r: Records<'_>, actor: Actor) -> Patrol<'_, Gun<'_>> {
    Patrol {
        r,
        actor,
        host: Gun { r, actor },
    }
}

pub(crate) fn touch(r: Records<'_>, actor: Actor, other: Actor, _parts: u32) {
    let owner = patrol(r, actor);
    if !owner.dying() {
        super::vehicle::encounter(r, actor, other);
        owner.react(other);
    }
}

pub(super) fn handle(r: Records<'_>, message: Call) -> u32 {
    let owner = || patrol(r, Actor::at(message.actor).expect("patrol actor"));
    match message.kind() {
        Method::Size => return 360,
        Method::Init => {
            #[cfg(feature = "module-tests")]
            message.dispatch(handler::ANIMATED);
            #[cfg(not(feature = "module-tests"))]
            message.local(handler::ANIMATED, || super::vehicle::handle(r, message));
            owner().initialize(|| message.definition(r));
        }
        Method::Nearest => vehicle::follow(r, owner().actor),
        Method::Contact => {
            if let Some(other) = Actor::at(message.argument) {
                touch(r, owner().actor, other, message.extra);
            }
        }
        Method::Packet => {
            let unit = owner();
            if unit.dying() {
                return message.actor;
            }
            let damage = message.common(r);
            if damage as i32 > 0
                && let Some(packet) = message.packet()
                && let Some(attacker) = Actor::at(packet.source)
            {
                unit.react(attacker);
            }
            return damage;
        }
        Method::Impact => {
            let unit = owner();
            if !unit.dying() {
                message.common(r);
                if let Some(impact) = message.impact()
                    && let Some(attacker) = Actor::at(impact.source)
                {
                    unit.react(attacker);
                }
            }
        }
        Method::Death => {
            let unit = owner();
            if !unit.dying() {
                unit.stop();
            }
        }
        Method::Tick => {
            if let Some(order) = owner().tick(message.argument)
                && let Some(pass) = message.limits()
            {
                // Tick callbacks can replace Z. Update just X on their result.
                let mut limits = pass.get();
                limits.patrol(order);
                pass.set(limits);
            }
        }
        Method::Draw => return super::drawing::model(r, message.actor, owner().groups()).into(),
        Method::Color => return owner().groups().into(),
        Method::Read if message.argument == 6 => return owner().goal() as u32,
        _ => return message.common(r),
    }
    0
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_patrol_actor_method(message: Call) -> u32 {
    // SAFETY: the dispatcher supplies the matching payload and owns all
    // synchronous callbacks on this thread. Size needs no live actor key.
    unsafe { enter(|r| handle(r, message)) }
}
