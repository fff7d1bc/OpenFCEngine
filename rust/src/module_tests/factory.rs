//! Exercise setup in isolation from allocation and rendering.
use crate::{
    actors::Actor,
    actors_ffi::{self, Call, factory::Request},
    geometry::Vec3,
    mission::State,
    records::enter,
};

type Create = extern "C" fn(*const Request) -> u32;
type Socket = extern "C" fn(u32, u32, *mut Vec3);

#[derive(Clone, Copy)]
pub struct Hooks {
    pub create: Option<Create>,
    pub socket: Option<Socket>,
}
static HOOKS: State<Hooks> = State::new(Hooks {
    create: None,
    socket: None,
});

#[unsafe(no_mangle)]
extern "C" fn fc_test_factory(create: Option<Create>, socket: Option<Socket>) {
    HOOKS
        .try_with(|hooks| *hooks = Hooks { create, socket })
        .unwrap();
}

pub fn hooks() -> Hooks {
    HOOKS.try_with(|hooks| *hooks).unwrap()
}

// SAFETY: the isolated fixtures own the same complete construction
// messages as the simulation and retain their payloads until return.
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_initialize_actor(call: Call) {
    unsafe { enter(|r| call.initialize(r)) }
}

#[unsafe(no_mangle)]
extern "C" fn fc_attach_player_proxy(owner: u32) -> u32 {
    let owner = Actor::at(owner).expect("proxy owner");
    unsafe { enter(|r| actors_ffi::player::proxy(r, owner)) }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_initialize_child(key: u32, request: *const Request) {
    let actor = Actor::at(key).expect("fixture child");
    unsafe { enter(|r| actors_ffi::factory::fixture_child(r, actor, &*request)) }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_initialize_link(call: Call) {
    unsafe { enter(|r| call.initialize_link(r)) }
}

#[unsafe(no_mangle)]
extern "C" fn fc_create_part(
    owner: u32,
    definition: u32,
    index: u32,
    slot: u32,
    squad: i32,
) -> u32 {
    let actor = Actor::at(owner).expect("fixture owner");
    unsafe {
        enter(|r| actors_ffi::factory::fixture_part(r, actor, definition, index, slot, squad != 0))
    }
}
