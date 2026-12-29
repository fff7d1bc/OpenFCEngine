//! Mission loader entry points. The actor index also inspects individual slots.

mod archive;
pub(crate) mod definitions;
pub(crate) mod delivery;
pub(crate) mod setup;

#[cfg(feature = "module-tests")]
use crate::catalogue::{actors, chunks, descriptors, graphs};

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_actor_handler(class: u32) -> u32 {
    actors::lookup(class)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_catalog_slot(class: u32) -> u32 {
    actors::slot(class)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_catalog_handler(slot: u32) -> u32 {
    actors::handler(slot)
}

use crate::{pool_ffi::storage, records::Records};

#[cfg(feature = "module-tests")]
pub(crate) fn with_records<T>(operation: impl for<'a> FnOnce(Records<'a>) -> T) -> T {
    // SAFETY: the fixture keeps its game directory mapped on this thread.
    unsafe { crate::records::enter(operation) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_chunk_header(base: u32, bytes: u32, tag: u32, id: u32) -> u32 {
    with_records(|r| chunks::header(r, base, bytes, tag, id))
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_chunk_body(base: u32, bytes: u32, tag: u32, id: u32) -> u32 {
    with_records(|r| chunks::body(r, base, bytes, tag, id))
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_add_descriptor(entry: u32) {
    with_records(|r| descriptors::add(r, entry));
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_has_descriptor(entry: u32) -> i32 {
    with_records(|r| (descriptors::matching(r, entry) != 0).into())
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_find_descriptor(tag: u32, id: u32) -> u32 {
    with_records(|r| descriptors::find(r, tag, id))
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_clear_descriptors() {
    with_records(|r| descriptors::clear(r, storage::release));
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_register_rpns(entry: u32) {
    with_records(|r| descriptors::register_rpns(r, entry, storage::release));
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_discard_duplicate(entry: u32) {
    storage::release(entry);
}

use crate::{
    catalogue::queue::Queue,
    mission::State,
    mission::phase::{LEAVE, PHASE},
};

static PENDING: State<Queue> = State::new(Queue::empty());

fn pending<T>(operation: impl FnOnce(&mut Queue) -> T) -> T {
    PENDING
        .try_with(operation)
        .expect("reentrant resource queue")
}

pub(crate) fn reset() {
    archive::reset();
    pending(|q| *q = Queue::empty());
}

pub(crate) fn reject(r: Records<'_>) {
    while let Some(item) = pending(|q| q.pop(r)) {
        storage::release(item);
    }
    r.set_u32(PHASE, LEAVE);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_reset_resource_queue() {
    reset();
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_reject_resource_queue() {
    with_records(reject)
}

#[cfg(feature = "module-tests")]
mod fixture {
    use super::*;
    #[unsafe(no_mangle)]
    extern "C" fn fc_poll_resource_queue() {
        with_records(delivery::poll)
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_test_enqueue_resource(item: u32) {
        with_records(|r| pending(|q| q.append(r, item)));
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_take_resource() -> u32 {
        with_records(|r| pending(|q| q.take(r)).unwrap_or_default())
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_load_sprite_sequence(item: u32) -> i32 {
        with_records(|r| delivery::sequence(r, item).into())
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_load_route_graph(item: u32) -> i32 {
        with_records(|r| delivery::graph(r, item).into())
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_load_stream_index(item: u32) {
        unsafe extern "C" {
            fn fc_stream_set_resources(table: u32);
        }
        with_records(|r| {
            delivery::speech(r, item);
            // SAFETY: the isolated mission fixture records the published table.
            unsafe { fc_stream_set_resources(crate::stream_ffi::resources()) };
        })
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_load_level_rules(item: u32) {
        with_records(|r| crate::schedule::start::load(r, item, crate::random::primary))
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_test_load_rules(item: u32, draw: extern "C" fn() -> u32) {
        with_records(|r| crate::schedule::start::load(r, item, || draw()))
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_set_graph_node_flag(slot: u32, command: u32, index: u32) {
    with_records(|r| graphs::set_closed(r, slot, command, index));
}
