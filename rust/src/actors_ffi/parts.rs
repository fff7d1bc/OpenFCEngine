//! Attached actor methods reuse the incoming message for every synchronous
//! forward. Only its recipient changes. A child never retains the payload.
use super::{Actor, Call, Records, retire};
use crate::actors::{
    aiming, handler,
    messages::Method,
    mounted,
    parts::{self, Owner, Reply},
};
use crate::playback::{self, Playback, Start};
use crate::weapons_ffi::Services;

pub(super) fn remains(r: Records<'_>, message: Call) -> u32 {
    match message.kind() {
        Method::Size => parts::REMAINS_BYTES,
        Method::Init => {
            message.initialize_remains(r);
            0
        }
        Method::Death | Method::Tick => 0,
        _ => message.common(r),
    }
}

fn deliver(
    r: Records<'_>,
    message: Call,
    reply: Reply,
    init: impl FnOnce(),
    forward: impl FnOnce(Call, u32),
) -> u32 {
    let actor = message.actor;
    match reply {
        Reply::Return(value) => return value,
        Reply::Common => return message.common(r),
        Reply::Initialize => init(),
        Reply::Animate => {
            // Read the signed frame after the step's callbacks.
            Playback(actor + 160).step(r, Actor::at(actor), message.argument, 0);
            let frame = r.u16(actor + 172) as i16;
            playback::bounds(r, actor + 40, frame as u32);
        }
        Reply::Forward(target, actor) => forward(message.for_actor(actor), target),
    }
    0
}

pub(super) fn linked(r: Records<'_>, message: Call) -> u32 {
    let reply = parts::model(r, message.actor, message.kind(), message.argument);
    deliver(
        r,
        message,
        reply,
        || message.initialize_link(r),
        |call, target| {
            call.dispatch(r, target);
        },
    )
}

pub(super) fn child(r: Records<'_>, message: Call) -> u32 {
    let reply = parts::child(r, message.actor, message.kind(), message.argument);
    deliver(
        r,
        message,
        reply,
        || message.initialize_part(r),
        |call, target| {
            let group = if target == handler::CARRIER {
                Owner::Carrier
            } else {
                Owner::Squad
            };
            call.local(target, || owner(r, call, group));
        },
    )
}

struct Attachment<'a>(Records<'a>, Call<'a>);

impl<const PROBE: bool> aiming::Events for Services<PROBE> {
    fn step(&self, r: Records<'_>, part: Actor, elapsed: u32) -> u32 {
        Playback(part.key() + aiming::CLOCK).step(r, Some(part), elapsed, 0)
    }
    fn bounds(&self, r: Records<'_>, part: Actor, frame: i16) {
        playback::bounds(r, part.shape().key(), frame as u32)
    }
    fn stage(&self, r: Records<'_>, part: Actor) {
        Playback(part.key() + aiming::CLOCK).start(r, 1, Start::Forward, 1);
    }
}

impl parts::Events for Attachment<'_> {
    fn animated(&self) -> u32 {
        self.1.dispatch(self.0, handler::ANIMATED)
    }
    fn definition(&self) -> u32 {
        self.1.definition(self.0)
    }
    fn references(&self) -> u32 {
        self.1.references(self.0)
    }
    fn create(&self, definition: u32, index: u32, model: u32, squad: bool) -> u32 {
        let owner = Actor::at(self.1.actor).expect("part owner");
        crate::actors::factory::create_part(
            self.0,
            &super::Host,
            owner,
            definition,
            index,
            model,
            squad,
        )
    }
    fn queue(&self, part: u32) {
        super::actor_effects::queue(self.0, Actor::at(part).expect("constructed part"));
    }
    fn draw(&self, actor: u32) {
        self.1.for_actor(actor).common(self.0);
    }
    fn step(&self, part: u32) {
        if let Some(part) = Actor::at(part) {
            mounted::update(
                self.0,
                part,
                self.1.argument,
                &Services::<{ cfg!(feature = "module-tests") }>,
            );
        }
    }
    fn injury(&self, part: u32, previous: i16) {
        if let Some(part) = Actor::at(part) {
            super::vitals::injury(self.0, part, previous.into());
        }
    }
    fn retire(&self, part: Actor) {
        retire(self.0, part);
    }
}

fn owner(r: Records<'_>, message: Call, group: Owner) -> u32 {
    group.handle(r, message.actor, message.kind(), &Attachment(r, message))
}

pub(super) fn carrier(r: Records<'_>, message: Call) -> u32 {
    owner(r, message, Owner::Carrier)
}

pub(super) fn squad(r: Records<'_>, message: Call) -> u32 {
    owner(r, message, Owner::Squad)
}
