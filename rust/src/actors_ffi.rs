//! Host calls for the actor service. No record borrow crosses an external call.
use crate::actors::{
    self, Actor,
    selection::{self, Center, Events},
};
use crate::records::enter;
#[cfg(feature = "module-tests")]
use crate::schedule;
#[cfg(feature = "module-tests")]
unsafe extern "C" {
    pub(crate) fn fc_wide_model(
        instance: u32,
        attributes: *const core::ffi::c_void,
        groups: u32,
    ) -> i32;
}

#[cfg(not(feature = "module-tests"))]
use crate::effects_ffi::actors as actor_effects;
#[cfg(feature = "module-tests")]
use crate::module_tests::effects as actor_effects;

pub(crate) struct Host;
pub(crate) mod aircraft;
mod armed;
mod call;
pub(crate) use call::Call;
mod common;
mod component;
pub(crate) mod damage;
pub(crate) mod death;
mod delivery;
mod deploy;
pub(crate) mod drawing;
pub(crate) mod factory;
mod force;
pub(crate) mod fragments;
mod interactions;
mod parts;
pub(crate) mod patrol;
mod pickups;
pub(crate) mod pilots;
pub(crate) mod platforms;
pub(crate) mod player;
pub(crate) mod projectile;
pub(crate) mod props;
#[cfg(not(feature = "module-tests"))]
mod regions;
mod routes;
pub(crate) mod tick;
pub(crate) mod vehicle;
pub(crate) mod vitals;

/// Scenery and pickup items carry a private flag word. Actor drawing
/// passes the live actor flag address, which the renderer distinguishes.
#[cfg(not(feature = "module-tests"))]
pub(crate) fn draw_model(r: crate::records::Records<'_>, instance: u32, attributes: u32) -> i32 {
    crate::render_ffi::wide::model(
        r,
        crate::contacts::Shape::at(instance),
        crate::render::wide::Attributes::Local(attributes),
        1,
    )
    .into()
}
#[cfg(feature = "module-tests")]
pub(crate) fn draw_model(_: crate::records::Records<'_>, instance: u32, attributes: u32) -> i32 {
    // SAFETY: rendering consumes the attributes during this call.
    unsafe { fc_wide_model(instance, (&raw const attributes).cast(), 1) }
}

impl Events for Host {
    fn start(&mut self, sound: u8, id: u32, pos: Center) -> i8 {
        // SAFETY: the actor service runs on the game thread. The audio
        // interface consumes scalar values and can return a negative index.
        crate::sound::add(sound.into(), id, pos.x, pos.z) as i8
    }
    fn stop(&mut self, voice: i8) {
        crate::sound::stop(voice.into())
    }
    fn update(&mut self, voice: i8, pos: Center) {
        crate::sound::move_source(voice.into(), pos.x, pos.z)
    }
    fn run(&mut self, r: Records<'_>, actor: Actor, script: u32, dying: bool) {
        crate::scripts_ffi::run(r, script, dying.into(), u32::MAX, actor.key());
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_find_actor_by_id(id: u32) -> u32 {
    // SAFETY: actor lookups are synchronous on the simulation thread.
    unsafe { enter(|r| actors::by_id(r, id).map_or(0, Actor::key)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_find_actor_by_number(number: u32) -> u32 {
    // SAFETY: the actor list stays live during this synchronous lookup.
    unsafe { enter(|r| actors::by_number(r, number).map_or(0, Actor::key)) }
}

fn select(r: Records<'_>, view: u32) {
    selection::select(r, view == 1, &mut Host, |now| {
        SCHEDULER.with(|s| s.events.due(now))
    })
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_begin_actor_update(view: u32) {
    // SAFETY: the isolated selection fixture owns the live roster.
    unsafe { enter(|r| tick::Stages::begin(&Host, r, view == 1)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_finish_actor_update() {
    // SAFETY: the construction fixture owns the roster through the sweep.
    unsafe { enter(|r| tick::Stages::finish(&Host, r)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_select_roster(view: u32) {
    // SAFETY: fixtures supply the same live records as a complete turn.
    unsafe { enter(|r| select(r, view)) }
}

use crate::actors::{
    SCHEDULER,
    messages::{self, Destination},
};

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_session_signal(number: u32, message: u32, value: u32);
    #[cfg(feature = "module-tests")]
    fn fc_region_message(key: u32, command: u32, value: u32);
    #[cfg(feature = "module-tests")]
    fn fc_set_rule_uses(key: u32, command: u32, value: u32);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_reset_actor_schedule() {
    // SAFETY: mission setup has already installed the session record.
    unsafe {
        enter(|r| SCHEDULER.begin(r));
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_queue_actor_message(key: u32, command: u32, value: u32, defer: i32) -> i32 {
    let Some(actor) = Actor::at(key) else {
        return 0;
    };
    // SAFETY: synchronous mission call. send never calls into the host.
    unsafe {
        enter(|r| {
            SCHEDULER
                .with(|s| s.retries.send(r, actor, command, value, defer != 0))
                .into()
        })
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_service_actor_messages(elapsed: u32) {
    // SAFETY: input has been published. Reopen the current mission and
    // use the interval sampled before the observer ran.
    unsafe { enter(|r| SCHEDULER.with(|s| s.retries.advance(r, elapsed as u16))) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_notify_actor_list(selector: u32, key: u32, command: u32, value: u32) {
    // SAFETY: the fixture supplies the mission and roster for this call.
    unsafe { enter(|r| notify(r, selector, key, command, value)) }
}

pub(crate) fn notify(r: Records<'_>, selector: u32, key: u32, command: u32, value: u32) {
    // A special destination may reenter a script. No scheduler borrow
    // survives that call. Only module tests notify external observers.
    if selector == 0 {
        #[cfg(not(feature = "module-tests"))]
        crate::observation_ffi::events::signal(key, command, value);
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_session_signal(key, command, value)
        };
    }
    match messages::destination(selector, command) {
        Destination::Ignore => (),
        #[cfg(feature = "module-tests")]
        Destination::Region => unsafe { fc_region_message(key, command, value) },
        #[cfg(not(feature = "module-tests"))]
        Destination::Region => crate::regions::message(r, key, command, value),
        #[cfg(feature = "module-tests")]
        Destination::Rule => unsafe { fc_set_rule_uses(key, command, value) },
        #[cfg(not(feature = "module-tests"))]
        Destination::Rule => crate::schedule::set_uses(r, key, command, value),
        Destination::List(which) => {
            SCHEDULER.with(|s| s.retries.broadcast(r, which, key, command, value))
        }
    }
}

pub(crate) fn attribute(r: Records<'_>, number: u32, owner: u32, field: u32) -> u32 {
    let actor = if number == 0 {
        Actor::at(owner)
    } else {
        actors::by_number(r, number)
    };
    actor.map_or(0, |a| {
        Call::new(12, a.key(), field, 0).dispatch(a.handler(r))
    })
}

use crate::actors::storage::{Construction, Pool};
use crate::records::Records;
use core::mem;

impl Call<'_> {
    /// Keep observations of local delivery in the same order as the
    /// remaining host calls. The closures compile away in the player.
    fn local(self, handler: u32, invoke: impl FnOnce() -> u32) -> u32 {
        #[cfg(feature = "module-tests")]
        crate::module_tests::messages::start(handler, self);
        #[cfg(not(feature = "module-tests"))]
        let _ = handler;
        let result = invoke();
        #[cfg(feature = "module-tests")]
        crate::module_tests::messages::finish(handler, self, result);
        result
    }

    #[cfg(not(feature = "module-tests"))]
    fn dispatch(self, handler: u32) -> u32 {
        delivery::fc_actor_dispatch(handler, self)
    }

    #[cfg(feature = "module-tests")]
    fn dispatch(self, handler: u32) -> u32 {
        unsafe extern "C" {
            fn fc_actor_dispatch(handler: u32, message: Call) -> u32;
        }
        if let Some(result) = crate::module_tests::messages::deliver(handler, self) {
            return result;
        }
        // SAFETY: the isolated world supplies its own synchronous receivers.
        unsafe { fc_actor_dispatch(handler, self) }
    }
}

impl Pool for Host {
    fn allocate(&self, bytes: u32) -> Actor {
        Actor::at(crate::pool_ffi::storage::allocate(
            bytes,
            crate::pool::Route::Actor,
        ))
        .expect("actor pool allocation failed")
    }
    fn retire(&self, r: Records<'_>, actor: Actor) {
        use actors::storage::{self, Cause};
        storage::retire(
            r,
            actor,
            |program, cause, aiming| {
                let mode = match cause {
                    Cause::World => 1,
                    Cause::Command => 0,
                };
                if aiming {
                    actors::wreckage::CURRENT.script(mode);
                }
                crate::scripts_ffi::run(r, program, mode, u32::MAX, actor.key());
            },
            |voice| Events::stop(&mut Host, voice),
        );
    }
    fn release(&self, handler: u32, actor: Actor) {
        Call::new(5, actor.key(), 0, 0).dispatch(handler);
    }
    fn free(&self, actor: Actor) {
        // The sweep unlinks the actor and detaches all pending commands
        // before returning its key to the same pool.
        crate::pool_ffi::storage::release(actor.key())
    }
}

struct Initializer<'a>(Call<'a>);

impl Construction for Initializer<'_> {
    fn handler(&self, r: Records<'_>) -> u32 {
        self.0.initial_handler(r)
    }
    fn size(&self, handler: u32) -> u32 {
        Call::new(1, 0, 0, 0).dispatch(handler)
    }
    fn initialize(&self, handler: u32, actor: Actor) {
        self.0.for_actor(actor.key()).dispatch(handler);
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_allocate_actor(bytes: u32) -> u32 {
    // SAFETY: the simulation owns the pool and page directory on this thread.
    unsafe { enter(|r| SCHEDULER.allocate(r, &Host, bytes).key()) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_create_actor(request: u32) -> u32 {
    // SAFETY: the request is a live mission descriptor on the game thread.
    unsafe {
        enter(|r| {
            SCHEDULER
                .create(r, &Host, &Initializer(Call::new(2, 0, request, 0)))
                .key()
        })
    }
}

pub(crate) fn service_spawns(r: Records<'_>, elapsed: u32) {
    actors::orders::spawns::end_turn(
        r,
        elapsed,
        |program| crate::scripts_ffi::run(r, program, 0, u32::MAX, 0),
        |key| {
            let request = Initializer(Call::new(2, 0, key, 0));
            SCHEDULER.order(r, &Host, &request);
        },
    );
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_create_ordered_actor(request: u32) -> u32 {
    // SAFETY: as for fc_create_actor. The caller needs the assigned ID.
    unsafe { enter(|r| SCHEDULER.order(r, &Host, &Initializer(Call::new(2, 0, request, 0)))) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_create_local_actor(request: *const factory::Request) -> u32 {
    assert!(!request.is_null());
    // SAFETY: the C caller keeps this request live across synchronous
    // size and initialization calls. Each delivery reads its current tag.
    let init = Initializer(unsafe { Call::from_local(request) });
    unsafe { enter(|r| construct(r, &init)) }
}

pub(crate) fn construct(r: Records<'_>, request: &impl Construction) -> u32 {
    SCHEDULER.create(r, &Host, request).key()
}

pub(crate) fn create_setup(r: Records<'_>, setup: &actors::factory::Setup) -> Option<Actor> {
    // Reject a missing runtime request before asking for a size or
    // touching the pool, the ID counter or the published actor list.
    if factory::requires_child(setup.handler) {
        return None;
    }
    let init = Initializer(Call::load(setup));
    Some(SCHEDULER.create(r, &Host, &init))
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_create_setup_actor(setup: *const actors::factory::Setup) -> u32 {
    assert!(!setup.is_null());
    // SAFETY: the caller keeps the four borrowed words live through setup.
    unsafe { enter(|r| create_setup(r, &*setup).map_or(0, Actor::key)) }
}

pub fn retire(r: Records<'_>, actor: Actor) {
    Pool::retire(&Host, r, actor);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_retire_actor(key: u32) {
    if let Some(actor) = Actor::at(key) {
        // SAFETY: callers own a live actor or an unswept retired record.
        unsafe { enter(|r| retire(r, actor)) }
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_clear_actors() {
    // SAFETY: mission teardown runs before pool disposal.
    unsafe { enter(|r| SCHEDULER.clear(r, &Host)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_update_script_timers(elapsed: u32) {
    // SAFETY: the fixture supplies the mission's timer bank.
    unsafe { enter(|r| schedule::advance_timers(r, elapsed)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_update_mission_schedule(elapsed: u32) {
    // SAFETY: the fixture supplies live rule records and script callbacks.
    unsafe {
        enter(|r| {
            schedule::run_rules(r, elapsed, |p| {
                crate::scripts_ffi::run(r, p, 0, u32::MAX, 0)
            })
        })
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_sweep_actors() {
    // SAFETY: the end-of-tick sweep runs with valid mission storage.
    unsafe { enter(|r| SCHEDULER.sweep(r, &Host)) }
}

use crate::weapons::area::Impact;

pub(crate) fn send_impact(handler: u32, target: Actor, impact: Impact) {
    Call::hit(target.key(), &impact).dispatch(handler);
}

const _: () = {
    assert!(mem::size_of::<Impact>() == 12 && mem::align_of::<Impact>() == 4);
    assert!(mem::offset_of!(Impact, id) == 0 && mem::offset_of!(Impact, source) == 4);
    assert!(mem::offset_of!(Impact, amount) == 8 && mem::offset_of!(Impact, kind) == 10);
};

impl actors::commands::Events for Host {
    fn impact(&mut self, handler: u32, actor: Actor, amount: u16) {
        let hit = Impact {
            id: 0,
            source: 0,
            amount,
            kind: 1,
        };
        send_impact(handler, actor, hit);
    }
    fn retire(&mut self, r: Records<'_>, actor: Actor) {
        Pool::retire(self, r, actor)
    }
    fn stop(&mut self, voice: i8) {
        Events::stop(self, voice)
    }
    fn effect(&mut self, r: Records<'_>, actor: Actor, id: u8, start: bool) {
        actor_effects::set(r, actor, id, start);
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_process_actor_commands() {
    // SAFETY: the active array belongs to this simulation tick. The pass
    // re-reads both its length and each actor between dispatches.
    unsafe { enter(|r| actors::commands::process(r, &mut Host)) }
}

use crate::actors::active::{self, Dispatch, Event, Limits};

impl Dispatch for Host {
    fn send(&mut self, actor: Actor, handler: u32, event: Event, limits: Option<&mut Limits>) {
        Call::event(actor.key(), event, limits).dispatch(handler);
    }
    fn injury(&mut self, r: Records<'_>, actor: Actor, channels: u16) {
        actor_effects::injury(r, actor, channels);
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_broadcast_active(method: u32, argument: u32, extra: u32) {
    // SAFETY: synchronous broadcast on the simulation thread. The release
    // limits belong to this pass, including when a handler starts another.
    unsafe {
        enter(|r| {
            active::broadcast(
                r,
                &mut Host,
                Event {
                    method,
                    argument,
                    extra,
                },
            )
        })
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_process_active() {
    // SAFETY: the caller fixture owns the live actor list.
    unsafe { enter(|r| tick::Stages::health(&Host, r)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_publish_actor_palette() {
    // SAFETY: synchronous palette update in the world clock pass.
    unsafe { enter(active::palette) }
}

struct Contacts<'a, const LIVE: bool>(Records<'a>);

impl<const LIVE: bool> actors::pairs::Events for Contacts<'_, LIVE> {
    fn accepts(&mut self, actor: Actor, handler: u32, other: Actor) -> bool {
        let request = Call::new(10, actor.key(), other.key(), 0);
        use actors::pairs::Query;
        match actors::pairs::query(self.0, handler, actor, other) {
            Query::Projectile => {
                request.local(handler, || {
                    assert!(LIVE, "projectile in isolated grid");
                    crate::weapons::projectile::accepts(self.0, handler, actor, other).into()
                }) != 0
            }
            Query::Pickup => {
                request.local(handler, || {
                    assert!(LIVE, "pickup in isolated grid");
                    actors::pickups::query(self.0, &pickups::Host(self.0), actor, other).into()
                }) != 0
            }
            Query::Supply => {
                request.local(handler, || {
                    assert!(LIVE, "supply pad in isolated grid");
                    actors::pickups::pad::query(self.0, actor, other);
                    1
                }) != 0
            }
            Query::Common => {
                request.local(handler, || {
                    #[cfg(feature = "module-tests")]
                    crate::module_tests::contacts::observe(
                        6,
                        actor.key(),
                        request.selector(),
                        other.key(),
                    );
                    1
                }) != 0
            }
            Query::Decided(accepted) => request.local(handler, || accepted.into()) != 0,
            Query::Ask => request.dispatch(handler) != 0,
        }
    }

    fn hit(&mut self, actor: Actor, handler: u32, other: Actor, parts: u32) {
        use actors::pairs::{Receiver, recipient};
        let call = Call::new(11, actor.key(), other.key(), parts);
        match recipient(self.0, handler, actor) {
            Receiver::Player(pilot) => call.local(handler, || {
                assert!(LIVE, "grid unit test entered player damage");
                crate::damage::player_contact(
                    self.0,
                    &mut Host,
                    pilot,
                    crate::damage::Contact::Actor(other),
                );
                0
            }),
            Receiver::Projectile => call.local(handler, || {
                assert!(LIVE, "projectile in isolated grid");
                crate::weapons::projectile::contact(self.0, handler, actor, other);
                0
            }),
            Receiver::Pickup => call.local(handler, || {
                assert!(LIVE, "pickup in isolated grid");
                actors::pickups::collect(self.0, &pickups::Host(self.0), actor, other);
                0
            }),
            Receiver::Vehicle => call.local(handler, || {
                assert!(LIVE, "grid unit test entered vehicle damage");
                vehicle::touch(self.0, actor, other, parts);
                0
            }),
            Receiver::Ignore => call.local(handler, || 0),
            Receiver::Actor => call.dispatch(handler),
        };
    }
}

#[cfg(not(feature = "module-tests"))]
pub(crate) fn prepare_contacts(r: Records<'_>) {
    actors::grid::prepare(r, &mut Contacts::<true>(r));
}

#[cfg(feature = "module-tests")]
fn prepare<const LIVE: bool>() {
    // SAFETY: the world update owns the live roster and both view lists.
    unsafe { enter(|r| actors::grid::prepare(r, &mut Contacts::<LIVE>(r))) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_prepare_contacts() {
    prepare::<true>();
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_test_grid_contacts() {
    prepare::<false>();
}

pub(crate) fn platform_yaw(actor: Actor, handler: u32) -> u32 {
    Call::new(15, actor.key(), 0, 0).dispatch(handler)
}

pub(crate) fn surface_impact(actor: Actor, id: u32, amount: u16) {
    let impact = Impact {
        id,
        source: 0,
        amount,
        kind: 1,
    };
    let message = Call::hit(actor.key(), &impact);
    // The impact lives through all nested callbacks. A stand-alone
    // movement fixture can observe the impact without a full pilot.
    #[cfg(feature = "module-tests")]
    crate::module_tests::messages::surface(message);
    #[cfg(not(feature = "module-tests"))]
    unsafe {
        enter(|r| damage::receive(r, message, crate::damage::Recipient::Player));
    }
}
