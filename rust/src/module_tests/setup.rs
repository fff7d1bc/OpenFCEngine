//! The actor-data fixture observes placements. The fire fixture counts
//! the descriptor queries that prepare each weapon before its first shot.
use crate::records::Records;

unsafe extern "C" {
    fn trap_create_mission_prop(definition: u32, model: u32) -> i32;
    fn trap_insert_permanent_sprite(definition: u32);
    fn trap_find_descriptor(tag: u32, id: u32) -> u32;
}

// SAFETY: fixture callbacks receive only keys for the current host process.
pub fn prop(_: Records<'_>, definition: u32, model: u32) {
    unsafe {
        trap_create_mission_prop(definition, model);
    }
}
pub fn sprite(_: Records<'_>, definition: u32) {
    unsafe {
        trap_insert_permanent_sprite(definition);
    }
}
pub fn find(_: Records<'_>, tag: u32, id: u32) -> u32 {
    unsafe { trap_find_descriptor(tag, id) }
}

use crate::{
    catalogue::{definitions::ActorResource, setup},
    catalogue_ffi::{setup::Loader, with_records},
    pool_ffi::storage,
};

unsafe extern "C" {
    fn fc_test_actor_references(definition: u32, references: u32);
    fn fc_test_actor_data(class: u32, actor: *const ActorResource) -> i32;
}

pub fn resolved(definition: u32, references: u32) {
    // SAFETY: both keys belong to the synthetic actor awaiting construction.
    unsafe { fc_test_actor_references(definition, references) };
}

pub fn specialize(_: Records<'_>, class: u32, actor: &ActorResource) -> bool {
    // SAFETY: the actor setup fixture inspects a borrowed record until return.
    unsafe { fc_test_actor_data(class, actor) != 0 }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_read_actor_resource(item: u32, out: *mut ActorResource) -> i32 {
    let Some(actor) = with_records(|r| ActorResource::read(r, item)) else {
        return 0;
    };
    // SAFETY: the fixture supplies storage for one FcActorResource.
    unsafe { out.write(actor) };
    1
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_load_actor_data(actor: *const ActorResource, index: u32) -> i32 {
    // SAFETY: the fixture transfers a synthetic item with live references.
    let actor = unsafe { actor.read() };
    let class = setup::FIRST.wrapping_add(index);
    let result = with_records(|r| setup::dispatch(r, class, &actor, &Loader));
    storage::release(actor.item);
    result.into()
}

// The Cact fixture watches the one-shot terrain flag. The mission data
// fixture builds the real field with its own section table.
pub fn field(_: Records<'_>) -> bool {
    unsafe extern "C" {
        fn fc_test_build_flight_field();
    }
    // SAFETY: the isolated fixture owns the pending flag.
    unsafe { fc_test_build_flight_field() };
    true
}

#[unsafe(no_mangle)]
extern "C" fn fc_build_flight_field() {
    use crate::pool_ffi::storage;
    assert!(with_records(|r| crate::terrain::flight::build(
        r,
        storage::allocate,
        storage::release
    )));
}
