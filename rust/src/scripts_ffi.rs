//! Actors, level headers and the scheduler all invoke the same program
//! interpreter. Isolated callers can trap program submissions instead.
#[cfg(feature = "module-tests")]
pub(crate) use crate::module_tests::scripts::run;
use crate::{actors::Actor, actors_ffi::vitals, mission::codes, random, records::Records, scripts};
#[cfg(not(feature = "module-tests"))]
use crate::{
    actors::{
        SCHEDULER,
        orders::spawns::{self, Selection},
        props,
    },
    actors_ffi::{self, Host},
    catalogue::graphs,
    scripts::Recipient,
};

#[cfg(not(feature = "module-tests"))]
struct Mission<'a>(Records<'a>);

#[cfg(not(feature = "module-tests"))]
impl scripts::Services for Mission<'_> {
    fn draw(&self) -> u32 {
        random::primary()
    }
    fn speech(&self, key: u32, owner: Option<u32>, priority: bool) -> u32 {
        crate::stream_ffi::speech(self.0, key, owner, priority)
    }
    fn query(&self, number: u32, owner: u32, field: u32) -> u32 {
        actors_ffi::attribute(self.0, number, owner, field)
    }
    fn send(&self, to: Recipient, command: u32, value: u32) {
        use Recipient::*;
        let r = self.0;
        match to {
            Owner(key) => {
                if let Some(actor) = Actor::at(key) {
                    SCHEDULER.with(|s| s.retries.send(r, actor, command, value, true));
                }
            }
            Number(key) => actors_ffi::notify(r, 0, key, command, value),
            Group(key) => actors_ffi::notify(r, 1, key, command, value),
            Team(key) => actors_ffi::notify(r, 2, key, command, value),
            Graph(slot) => graphs::set_closed(r, slot, command, value),
            Spawn(key) => spawns::select(r, Selection::Id(key), command, value, |_| {}),
            SpawnGroup(key) => spawns::select(r, Selection::Group(key), command, value, |_| {}),
            Prop(key) => props::edit(r, &Host, key, command, value),
        }
    }
}

#[cfg(not(feature = "module-tests"))]
pub(crate) fn run(r: Records<'_>, program: u32, event: u32, initial: u32, owner: u32) -> u32 {
    crate::observation_ffi::events::script(r, program, initial);
    scripts::run(r, &Mission(r), program, event, initial, owner)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_initialize_scripts() {
    // SAFETY: mission setup has allocated the four script banks.
    unsafe { crate::records::enter(|r| scripts::initialize(r, random::primary)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_stop_scripts() {
    // SAFETY: the shared stack still exists at the start of teardown.
    unsafe { crate::records::enter(scripts::stop) }
}

struct Health;

impl codes::Health for Health {
    fn initialize(&self, r: Records<'_>, meter: u32, limit: i32) {
        vitals::initialize(r, meter, limit, limit);
    }
    fn injury(&self, r: Records<'_>, actor: Actor, previous: i32) {
        vitals::injury(r, actor, previous);
    }
}

pub(crate) fn apply(r: Records<'_>, digits: u32, player: u32) -> bool {
    codes::apply(r, &Health, digits, player)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_apply_code(digits: u32, player: u32) -> i32 {
    // SAFETY: the live shortcut input is read on the simulation thread.
    unsafe { crate::records::enter(|r| apply(r, digits, player).into()) }
}
