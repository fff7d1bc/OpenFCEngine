//! Mission splits and the pair pass can deliver the same vehicle hit.
//! Only packets and explicit impacts borrow a message payload.
use super::{Call, Host, damage::receive};
use crate::{
    actors::{Actor, vehicle},
    damage::{self, Contact, Recipient},
    random,
    records::{Records, enter},
};

pub(super) fn encounter(r: Records<'_>, actor: Actor, other: Actor) {
    if let Some(front) = vehicle::encounter(r, actor, other) {
        #[cfg(feature = "module-tests")]
        crate::module_tests::contacts::observe(6, front.key(), 11, other.key());
        damage::contact(r, &mut Host, front, Contact::Actor(other));
    }
}

pub(crate) fn touch(r: Records<'_>, actor: Actor, other: Actor, _parts: u32) {
    vehicle::hit(r, actor, || encounter(r, actor, other), random::primary);
}

use super::Limits;
use crate::playback::{self, Playback, Start};
use crate::{
    actors::{
        messages::Method,
        vehicle::{
            animated::{self, Body, Events},
            motion,
        },
    },
    terrain_ffi,
    weapons_ffi::impact,
};
use core::ptr;

fn hit(r: Records<'_>, message: Call) {
    let actor = Actor::at(message.actor).expect("animated vehicle");
    if message.kind() == Method::Contact {
        let other = Actor::at(message.argument).expect("vehicle contact");
        touch(r, actor, other, message.extra);
    } else {
        vehicle::hit(
            r,
            actor,
            || {
                receive(r, message, Recipient::Ordinary);
            },
            random::primary,
        );
    }
}

fn floor(r: Records<'_>, point: [i32; 3], normal: bool) -> motion::Surface {
    terrain_ffi::query(r, point, normal, false, false).map(|s| (s.height, s.normal))
}

pub(super) fn pose(r: Records<'_>, actor: Actor) {
    motion::pose(r, actor, |point, normal| floor(r, point, normal))
}

pub(super) fn drive(r: Records<'_>, actor: Actor, elapsed: u32) -> u32 {
    let changes = super::routes::update(r, actor.key() + vehicle::ROUTE, elapsed, actor);
    motion::after_route(r, actor, elapsed, changes, |point, normal| {
        floor(r, point, normal)
    })
}

struct VehicleHost<'a> {
    r: Records<'a>,
    actor: Actor,
}

// Animation services consume scalar keys in the live vehicle.
impl Events for VehicleHost<'_> {
    fn start(&self, config: u32, graph: u32) {
        let a = self.actor.key();
        super::routes::start(self.r, config, a + vehicle::ROUTE, graph, self.actor);
    }
    fn pose(&self) {
        pose(self.r, self.actor);
    }
    fn register(&self) {
        crate::terrain::register_support(self.r, self.actor, 0)
    }
    fn unregister(&self) {
        crate::terrain::unregister_support(self.r, self.actor)
    }
    fn initialize(&self, table: u32, clip: u8) {
        Playback(self.actor.key() + animated::CLOCK).initialize(
            self.r,
            table,
            Start::Forward,
            clip.into(),
        )
    }
    fn select(&self, clip: u8) {
        Playback(self.actor.key() + animated::CLOCK).start(self.r, clip.into(), Start::Forward, 1);
    }
    fn step(&self, elapsed: u32) -> u32 {
        Playback(self.actor.key() + animated::CLOCK).step(self.r, Some(self.actor), elapsed, 0)
    }
    fn bounds(&self, frame: i16) {
        playback::bounds(self.r, self.actor.shape().key(), frame as u32)
    }
    fn impact(&self, selector: u8, mask: u8) {
        unsafe { impact::emit(self.r, self.actor, selector, ptr::null(), mask.into(), 0) }
    }
    fn cadence(&self, elapsed: u32) {
        let weapon = self.actor.key() + animated::WEAPON;
        #[cfg(not(feature = "module-tests"))]
        crate::weapons::cadence::update(
            self.r,
            &crate::weapons_ffi::Services::<false>,
            weapon,
            elapsed as u16,
            self.actor,
            0,
            1,
        );
        #[cfg(feature = "module-tests")]
        crate::module_tests::shots::check_vehicle(weapon, elapsed, self.actor.key());
    }
    fn drive(&self, elapsed: u32) -> u32 {
        drive(self.r, self.actor, elapsed)
    }
}

pub(super) fn handle(r: Records<'_>, message: Call) -> u32 {
    let body = || {
        let actor = Actor::at(message.actor).expect("animated vehicle");
        Body {
            actor,
            r,
            host: VehicleHost { actor, r },
        }
    };
    match message.kind() {
        Method::Size => return animated::SIZE,
        Method::Init => {
            message.common(r);
            body().initialize(message.definition(r), || message.references(r));
        }
        Method::Packet | Method::Impact | Method::Contact => hit(r, message),
        Method::Death if body().terminal() => {}
        Method::Nearest => vehicle::follow(r, body().actor),
        Method::Tick => {
            #[cfg(not(feature = "module-tests"))]
            crate::observation_ffi::events::animated(r, message.actor);
            if let Some(changes) = body().tick(message.argument)
                && let Some(pass) = message.limits()
            {
                // A vehicle replaces both limits after its last callback.
                pass.set(Limits::vehicle(changes));
            }
        }
        Method::Read if message.argument == 6 => return body().goal() as u32,
        Method::Draw => {
            if let Some(groups) = body().groups() {
                return super::drawing::model(r, message.actor, groups).into();
            }
            return message.common(r);
        }
        Method::Release => {
            body().release();
            return message.common(r);
        }
        Method::Heading => return body().yaw() as u32,
        Method::Color => return body().groups().unwrap_or(1).into(),
        _ => return message.common(r),
    }
    0
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_animated_actor_method(message: Call) -> u32 {
    // SAFETY: the caller holds the matching synchronous message payload.
    unsafe { enter(|r| handle(r, message)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_move_vehicle(key: u32, elapsed: u32) -> u32 {
    // SAFETY: the route fixture owns this vehicle and its graph.
    unsafe { enter(|r| drive(r, Actor::at(key).expect("vehicle"), elapsed)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_animated_hit(message: Call) {
    // SAFETY: the caller supplies a synchronous 9, 11 or 14 message.
    unsafe { enter(|r| hit(r, message)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_vehicle_encounter(message: Call) {
    let actor = Actor::at(message.actor).expect("patrol vehicle");
    let other = Actor::at(message.argument).expect("patrol contact");
    // SAFETY: patrol method 11 supplies the two current actor keys.
    unsafe { enter(|r| encounter(r, actor, other)) }
}
