//! Actor drawing depends on live flag identity and on the order of two
//! passes over a view. Dispatch may change the next model or shadow.
use super::Call;
#[cfg(feature = "module-tests")]
use super::enter;
use crate::actors::fields;
use crate::{
    actors::{Actor, grid},
    records::Records,
};

pub(crate) fn groups(r: Records<'_>, actor: Actor) -> u8 {
    Call::new(16, actor.key(), 0, 0).dispatch(actor.handler(r)) as u8
}

/// The wide renderer recognizes an actor by the location of its flag
/// word. A local copy would mark the same shape as scenery.
#[cfg(not(feature = "module-tests"))]
pub(crate) fn instance(
    r: Records<'_>,
    shape: crate::contacts::Shape,
    owner: Actor,
    groups: u8,
) -> u8 {
    crate::render_ffi::wide::model(
        r,
        shape,
        crate::render::wide::Attributes::Live(owner.key() + fields::FLAGS),
        groups.into(),
    )
    .into()
}
#[cfg(feature = "module-tests")]
pub(crate) fn instance(
    r: Records<'_>,
    shape: crate::contacts::Shape,
    owner: Actor,
    groups: u8,
) -> u8 {
    let flags = r.host_word(owner.key() + fields::FLAGS);
    // SAFETY: the model call consumes the address before it returns.
    unsafe { super::fc_wide_model(shape.key(), flags, groups.into()) as u8 }
}

fn draw(r: Records<'_>, actor: Actor, groups: u8) -> u8 {
    let shape = actor.shape();
    if r.u32(shape.key()) == 0 {
        return 0;
    }
    with_shifts(r, actor, || instance(r, shape, actor, groups))
}

pub(super) fn with_shifts<T>(r: Records<'_>, actor: Actor, draw: impl FnOnce() -> T) -> T {
    let (u, v) = actor.shifts(r);
    if u != 0 || v != 0 {
        crate::render_ffi::set_uv(r, u.into(), v.into());
    }
    let result = draw();
    // The draw may change the live selectors. Consult them again.
    if actor.shifts(r) != (0, 0) {
        crate::render_ffi::set_uv(r, 0, 0);
    }
    result
}

#[cfg(not(feature = "module-tests"))]
pub(crate) fn model(r: Records<'_>, actor: u32, groups: u8) -> u8 {
    draw(r, Actor::at(actor).expect("live actor"), groups)
}

#[cfg(feature = "module-tests")]
pub(crate) fn model(_: Records<'_>, actor: u32, groups: u8) -> u8 {
    unsafe extern "C" {
        fn fc_draw_actor(actor: u32, groups: u8) -> u8;
    }
    // SAFETY: isolated actor worlds supply their own synchronous renderer.
    unsafe { fc_draw_actor(actor, groups) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_draw_actor(actor: u32, groups: u8) -> u8 {
    // SAFETY: rendering runs on the game thread while the actor is live.
    unsafe { enter(|r| draw(r, Actor::at(actor).expect("live actor"), groups)) }
}

pub(crate) fn view(r: Records<'_>, slot: u32) {
    grid::draw(
        r,
        slot,
        |actor| {
            Call::new(3, actor.key(), 0, 0).dispatch(actor.handler(r));
        },
        |shape| crate::render::shadow::draw(r, &crate::render_ffi::Display, shape),
    );
    crate::render_ffi::wide::margins(r, slot);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_draw_view_actors(slot: u32) {
    unsafe { enter(|r| view(r, slot)) }
}
