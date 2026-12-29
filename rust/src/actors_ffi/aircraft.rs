//! The delivery scope owns every borrowed packet and actor record.
//! Sky Captain delegates individual messages to the shared flight handler.
use super::{Actor, Call, Records, enter};
#[cfg(feature = "module-tests")]
use crate::module_tests::flight as probe;
use crate::{
    actors::messages::Method,
    contacts,
    flight::{Aircraft, Airspace, WAIT_RESET},
    pool::Route,
    pool_ffi::storage,
    random,
    targeting::search,
    terrain_ffi,
};
#[cfg(not(feature = "module-tests"))]
use crate::{
    weapons::cadence,
    weapons_ffi::{Services, impact},
};

unsafe extern "C" {
    fn fc_player_fatal(format: *const core::ffi::c_char, ...) -> !;
}

pub(crate) struct Sky<'a>(pub(crate) Records<'a>);

impl Airspace for Sky<'_> {
    fn draw(&self) -> u32 {
        #[cfg(feature = "module-tests")]
        if let Some(draw) = probe::hooks().draw {
            return draw();
        }
        random::primary()
    }
    fn find(&self, actor: Actor, query: search::Query) -> Option<Actor> {
        #[cfg(feature = "module-tests")]
        if let Some(find) = probe::hooks().find {
            return Actor::at(find(actor.key(), query));
        }
        search::find(
            self.0,
            actor,
            query,
            || self.draw(),
            |start, end| terrain_ffi::surface(self.0, start, end, false) != 0,
        )
    }
    fn floor(&self, position: u32) -> i32 {
        let p = contacts::vector(self.0, position);
        terrain_ffi::query(self.0, p, false, false, false).map_or(0, |sample| sample.height)
    }
    fn height(&self, position: u32) -> i32 {
        #[cfg(feature = "module-tests")]
        if let Some(height) = probe::hooks().height {
            return height(position) as i32;
        }
        crate::terrain::flight::height(self.0, position) as i32
    }
    fn arm(&self, source: u32, controller: u32) {
        #[cfg(feature = "module-tests")]
        probe::hooks().arm.expect("aircraft gun setup")(source, controller);
        #[cfg(not(feature = "module-tests"))]
        cadence::initialize(self.0, source, controller);
    }
    fn service(&self, controller: u32, elapsed: u32, actor: Actor) {
        #[cfg(feature = "module-tests")]
        probe::hooks().service.expect("aircraft gun update")(
            controller,
            elapsed,
            actor.key(),
            0,
            1,
        );
        #[cfg(not(feature = "module-tests"))]
        cadence::update(
            self.0,
            &Services::<false>,
            controller,
            elapsed as u16,
            actor,
            0,
            1,
        );
    }
    fn retire(&self, pickup: Actor) {
        #[cfg(feature = "module-tests")]
        probe::hooks().retire.expect("captain pickup")(pickup.key());
        #[cfg(not(feature = "module-tests"))]
        super::retire(self.0, pickup);
    }
    fn impact(&self, actor: Actor, selector: u8, mask: u16) {
        #[cfg(feature = "module-tests")]
        probe::hooks().impact.expect("captain landing")(
            selector,
            actor.key(),
            core::ptr::null(),
            mask,
            2,
        );
        // SAFETY: the actor is live and no override record is supplied.
        #[cfg(not(feature = "module-tests"))]
        unsafe {
            impact::emit(self.0, actor, selector, core::ptr::null(), mask, 2)
        }
    }
    fn script(&self, actor: Actor, program: u32) {
        crate::scripts_ffi::run(self.0, program, 0, u32::MAX, actor.key());
    }
}

fn plane<'a>(r: Records<'a>, message: Call) -> Aircraft<'a> {
    Aircraft {
        r,
        actor: Actor::at(message.actor).expect("aircraft"),
    }
}

fn initialize(r: Records<'_>, message: Call) {
    message.common(r);
    plane(r, message).initialize(&Sky(r), message.definition(r));
}

fn flight(r: Records<'_>, message: Call) -> u32 {
    match message.kind() {
        Method::Size => return 308,
        Method::Init => initialize(r, message),
        Method::Tick => plane(r, message).update(&Sky(r), message.argument),
        Method::Death if plane(r, message).stop(&Sky(r)) => (),
        _ => return message.common(r),
    }
    0
}

fn captain(r: Records<'_>, message: Call) -> u32 {
    if message.kind() == Method::Size {
        return 312;
    }
    let captain = plane(r, message);
    let mark = |key| {
        if let Some(actor) = Actor::at(key) {
            captain.mark_source(actor.number(r).into());
        }
    };
    match message.kind() {
        Method::Init => {
            if captain
                .initialize_captain(
                    &Sky(r),
                    message.definition(r),
                    || initialize(r, message),
                    || storage::allocate(180, Route::Low),
                )
                .is_err()
            {
                // SAFETY: a static diagnostic with no format arguments.
                unsafe { fc_player_fatal(c"Cannot allocate Sky Captain state".as_ptr()) }
            }
            return 0;
        }
        Method::Tick => {
            if captain.movement() != WAIT_RESET {
                captain.update_captain(&Sky(r), message.argument);
            }
            return 0;
        }
        Method::Death if captain.movement() == WAIT_RESET => {
            captain.wait_for_restart(&Sky(r));
            return 0;
        }
        Method::Packet => {
            if let Some(packet) = message.packet() {
                mark(packet.source);
            }
        }
        Method::Contact => mark(message.argument),
        Method::Impact => {
            if let Some(impact) = message.impact() {
                captain.mark_source(impact.id);
            }
        }
        _ => (),
    }
    flight(r, message)
}

// SAFETY: the synchronous dispatcher supplies the actor and payload for
// the whole delivery. Size queries carry no actor.
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_aircraft_method(message: Call) -> u32 {
    unsafe { enter(|r| flight(r, message)) }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_sky_captain_method(message: Call) -> u32 {
    unsafe { enter(|r| captain(r, message)) }
}
