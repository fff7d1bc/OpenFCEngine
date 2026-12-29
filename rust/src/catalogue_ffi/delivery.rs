//! Poll through the last available block, then deliver one item at a
//! time. Both queues are unlocked whenever a loader or a script runs.
use super::{archive, definitions, pending, reject, setup};
use crate::{
    catalogue::{
        descriptors,
        dispatch::{self, Destination},
        graphs, sequences,
    },
    pool_ffi::storage,
    random,
    records::Records,
    schedule, terrain_ffi,
};

pub(super) fn sequence(r: Records<'_>, item: u32) -> bool {
    descriptors::unique(r, item, storage::release, sequences::load)
}

pub(super) fn graph(r: Records<'_>, item: u32) -> bool {
    descriptors::unique(r, item, storage::release, |r, key| {
        graphs::load(r, key, terrain_ffi::ranked)
    })
}

pub(super) fn speech(r: Records<'_>, item: u32) {
    crate::stream_ffi::set_resources(dispatch::speech(r, item));
}

fn deliver(r: Records<'_>, item: u32) -> bool {
    use Destination::*;
    match dispatch::route(r, item) {
        Actor => return definitions::admit(r, item),
        Audio => crate::sound::resource(item),
        Bitmap => crate::render_ffi::atlas::register(r, item),
        Effects => return setup::effects(r, item),
        Font => crate::hud::font::register(r, item),
        Graph => return graph(r, item),
        Grid => return terrain_ffi::level::grid(r, item),
        Keep => {}
        Model => return definitions::model(r, item),
        Pyramid => crate::sprites::palette::load(r, item, storage::allocate, storage::release),
        References => descriptors::register_rpns(r, item, storage::release),
        Release => storage::release(item),
        Rules => schedule::start::load(r, item, random::primary),
        Section => return terrain_ffi::level::section(r, item),
        Sequence => return sequence(r, item),
        Speech => speech(r, item),
        Template => return definitions::template(r, item),
    }
    true
}

pub(super) fn poll(r: Records<'_>) {
    archive::poll(r, |item| pending(|q| q.append(r, item)));
}

pub(crate) fn drain(r: Records<'_>) -> bool {
    poll(r);
    while let Some(item) = pending(|q| q.take(r)) {
        if !deliver(r, item) {
            // The failing loader has already released its own item.
            reject(r);
            return false;
        }
    }
    true
}
