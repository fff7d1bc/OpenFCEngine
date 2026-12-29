//! Actor factory tests supply the outcome of a wreck request without
//! needing a prop pool. Prop tests use the actual allocator path instead.
use crate::{actors::props::Request, actors_ffi, mission::State, records::enter};

type Wreck = extern "C" fn(u32, u32, u32, u32) -> i32;
static WRECK: State<Option<Wreck>> = State::new(None);

#[unsafe(no_mangle)]
extern "C" fn fc_test_wreck_prop(capture: Option<Wreck>) {
    WRECK.try_with(|hook| *hook = capture).unwrap();
}

pub fn wreck(id: u32, model: u32, duration: u32, pose: u32) -> bool {
    let capture = WRECK
        .try_with(|hook| *hook)
        .unwrap()
        .expect("unregistered wreck request");
    capture(id, model, duration, pose) != 0
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_create_prop(definition: u32, model: u32, duration: u32, pose: u32) -> i32 {
    // SAFETY: the host fixture owns the synthetic mission and its poses.
    unsafe {
        enter(|r| {
            let request = if pose == 0 {
                Request::Mission { definition }
            } else {
                Request::Wreck {
                    number: r.u16(definition),
                    pose,
                }
            };
            actors_ffi::props::fixture_create(r, request, model, duration).into()
        })
    }
}
