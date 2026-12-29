//! Only a construction message can inspect a borrowed request. Copy just
//! the fields selected by its handler, before any nested creation.
pub(crate) use super::call::Request;
use super::{Call, Host};
use crate::playback::{Playback, Start};
use crate::{
    actors::{
        Actor,
        factory::{self, Child, Seed, Services, Source},
        handler,
    },
    contacts::Shape,
    geometry::Vec3,
    records::Records,
    terrain_ffi,
};

/// A descriptor may construct a linked model, but these three handlers
/// can only be initialized from the corresponding runtime child request.
pub(super) fn requires_child(target: u32) -> bool {
    matches!(
        target,
        handler::PLAYER_PROXY | handler::COMPOUND_PART | handler::REMAINS
    )
}

impl Call<'_> {
    pub(super) fn initial_handler(self, r: Records<'_>) -> u32 {
        if let Some(request) = self.request() {
            return request.handler();
        }
        self.setup_record()
            .map_or_else(|| r.u32(self.argument), |s| s.handler)
    }

    fn source(self) -> Source {
        if let Some(request) = self.request() {
            if let Some(Child::Linked(link)) = request.selected(handler::LINKED_MODEL) {
                return Source::Linked(link);
            }
            return Source::Local(request.seed);
        }
        self.setup_record()
            .map_or(Source::Order(self.argument), Source::Loaded)
    }

    pub(crate) fn initialize(self, r: Records<'_>) {
        factory::initialize(r, &Host, actor(self.actor), self.source());
    }

    pub(crate) fn initialize_link(self, r: Records<'_>) {
        factory::linked(r, &Host, actor(self.actor), self.source());
    }

    pub(super) fn initialize_part(self, r: Records<'_>) {
        if let Some(request) = self.request()
            && let Some(Child::Part(part)) = request.selected(handler::COMPOUND_PART)
        {
            factory::part(r, &Host, actor(self.actor), request.seed, part);
        }
    }

    pub(super) fn initialize_remains(self, r: Records<'_>) {
        if let Some(request) = self.request()
            && let Some(Child::Remains(wreck)) = request.selected(handler::REMAINS)
        {
            factory::remains(r, &Host, actor(self.actor), request.seed, wreck);
        }
    }
}

pub(super) fn proxy(r: Records<'_>, body: Actor, call: Call) {
    if let Some(request) = call.request()
        && let Some(Child::Proxy(owner)) = request.selected(handler::PLAYER_PROXY)
    {
        factory::proxy(r, &Host, body, request.seed, owner.key());
    }
}

/// A runtime child keeps its request on the stack through allocation
/// and nested construction. Pilot delivery uses its own method table.
struct Runtime<'a> {
    r: Records<'a>,
    request: Request,
}

impl super::Construction for Runtime<'_> {
    fn handler(&self, _: Records<'_>) -> u32 {
        self.request.handler()
    }
    fn size(&self, target: u32) -> u32 {
        use crate::actors::parts;
        let call = Call::new(1, 0, 0, 0);
        match target {
            handler::LINKED_MODEL => call.local(target, || parts::LINK_BYTES),
            handler::COMPOUND_PART => call.local(target, || parts::PART_BYTES),
            handler::REMAINS => call.local(target, || parts::REMAINS_BYTES),
            _ => call.dispatch(target),
        }
    }
    fn initialize(&self, target: u32, body: Actor) {
        initialize_child(self.r, body, target, &self.request);
    }
}

fn initialize_child(r: Records<'_>, body: Actor, target: u32, request: &Request) {
    let call = Call::child(body.key(), request);
    match target {
        handler::LINKED_MODEL => call.local(target, || {
            call.initialize_link(r);
            0
        }),
        handler::COMPOUND_PART => call.local(target, || {
            call.initialize_part(r);
            0
        }),
        handler::REMAINS => call.local(target, || {
            call.initialize_remains(r);
            0
        }),
        _ => call.dispatch(target),
    };
}

#[cfg(feature = "module-tests")]
pub(crate) fn fixture_child(r: Records<'_>, body: Actor, request: &Request) {
    if request.handler() == handler::PLAYER_PROXY {
        let call = Call::child(body.key(), request);
        proxy(r, body, call);
    } else {
        initialize_child(r, body, request.handler(), request);
    }
}

// SAFETY for setup services: the simulation owns all actor and model
// records through the current call. No borrowed request or pose survives it.
impl Services for Host {
    fn effect(&self, r: Records<'_>, actor: Actor) {
        super::actor_effects::queue(r, actor);
    }
    fn clip(&self, r: Records<'_>, header: u32, track: u32) {
        Playback(track).initialize(r, header, Start::Forward, 0);
    }
    fn socket(&self, r: Records<'_>, shape: Shape, slot: u32) -> Vec3 {
        #[cfg(feature = "module-tests")]
        if let Some(socket) = crate::module_tests::factory::hooks().socket {
            let mut point = [0; 3];
            socket(shape.key(), slot, &mut point);
            return point;
        }
        shape.socket(r, slot)
    }
    fn spawn(&self, r: Records<'_>, seed: Seed, child: Child) -> u32 {
        let request = Request::child(seed, child);
        #[cfg(feature = "module-tests")]
        if let Some(capture) = crate::module_tests::factory::hooks().create {
            return capture(&request);
        }
        super::construct(r, &Runtime { r, request })
    }
    #[cfg(not(feature = "module-tests"))]
    fn prop(&self, r: Records<'_>, id: u32, model: u32, duration: u32, pose: u32) -> bool {
        use crate::actors::props::{Request, create};
        let wreck = Request::Wreck {
            number: id as u16,
            pose,
        };
        create(r, self, wreck, model, duration)
    }
    #[cfg(feature = "module-tests")]
    fn prop(&self, _: Records<'_>, id: u32, model: u32, duration: u32, pose: u32) -> bool {
        crate::module_tests::props::wreck(id, model, duration, pose)
    }
    fn tag(&self, handler: u32, impact: u8, part: u32, view: u32) -> u8 {
        crate::actors::wreckage::CURRENT.tag(handler, impact != 0, part, view)
    }
    fn ranked(&self, r: Records<'_>, position: Vec3, rank: i32) -> i32 {
        terrain_ffi::ranked(r, position, rank)
    }
    fn ground(&self, r: Records<'_>, position: Vec3) -> (i32, Vec3) {
        terrain_ffi::query(r, position, true, false, false)
            .map_or((0, [0, 65536, 0]), |sample| (sample.height, sample.normal))
    }
}

#[cfg(feature = "module-tests")]
pub(crate) fn fixture_part(
    r: Records<'_>,
    owner: Actor,
    definition: u32,
    index: u32,
    slot: u32,
    squad: bool,
) -> u32 {
    factory::create_part(r, &Host, owner, definition, index, slot, squad)
}

pub(crate) fn local(r: Records<'_>, actor: Actor, seed: Seed) {
    factory::initialize(r, &Host, actor, Source::Local(seed));
}

fn actor(key: u32) -> Actor {
    Actor::at(key).expect("factory actor")
}

// SAFETY for these entry points: the game thread supplies the selected
// request for this handler, and owns the destination until setup returns.
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_create_remains(owner: u32) -> u32 {
    unsafe { crate::records::enter(|r| factory::create_remains(r, &Host, actor(owner))) }
}
