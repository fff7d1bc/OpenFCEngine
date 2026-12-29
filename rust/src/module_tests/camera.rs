//! Observe camera requests from one linked caller at a time. Copy the
//! callback before invoking it so a fixture can reenter the simulation.
use crate::{actors::Actor, camera_ffi, mission::State, records::enter};

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_update_camera(actor: u32, elapsed: u32, steps: u32) {
    let actor = Actor::at(actor).expect("camera player");
    // SAFETY: the fixture supplies the view list and camera tables.
    unsafe { enter(|r| camera_ffi::update(r, actor, elapsed, steps)) }
}

type Draw = extern "C" fn() -> u32;
type Update = extern "C" fn(u32, u32, u32);
type Event = extern "C" fn(u32, u32);
#[derive(Clone, Copy)]
pub struct Hooks {
    pub draw: Option<Draw>,
    pub update: Option<Update>,
    pub shake: Option<Event>,
    pub latch: Option<Event>,
}
static HOOKS: State<Hooks> = State::new(Hooks {
    draw: None,
    update: None,
    shake: None,
    latch: None,
});

pub fn hooks() -> Hooks {
    HOOKS.try_with(|hooks| *hooks).unwrap()
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_camera(
    draw: Option<Draw>,
    update: Option<Update>,
    shake: Option<Event>,
    latch: Option<Event>,
) {
    HOOKS
        .try_with(|hooks| {
            *hooks = Hooks {
                draw,
                update,
                shake,
                latch,
            }
        })
        .unwrap();
}
