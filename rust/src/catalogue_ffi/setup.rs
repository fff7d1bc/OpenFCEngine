//! Mission templates share the active effect catalogue.
//! A definition and all its resource keys are borrowed until return.

use super::definitions::reject;
use crate::{
    catalogue::setup::{self, Services},
    geometry::Vec3,
    pool::Route,
    pool_ffi::storage,
    random,
    records::Records,
    regions::Placement,
    terrain_ffi,
};

pub(crate) struct Loader;

impl Placement for Loader {
    fn allocate(&self, bytes: u32) -> u32 {
        storage::allocate(bytes, Route::Actor)
    }
    fn ranked(&self, r: Records<'_>, point: Vec3, rank: i32) -> i32 {
        terrain_ffi::ranked(r, point, rank)
    }
    fn draw(&self) -> u32 {
        random::primary()
    }
}

#[cfg(feature = "module-tests")]
use crate::module_tests::setup as targets;
#[cfg(not(feature = "module-tests"))]
mod targets {
    use crate::{
        actors::props::{self, Request},
        actors_ffi::Host,
        records::Records,
    };
    pub use crate::{catalogue::descriptors::find, sprites::insert_permanent as sprite};
    pub fn prop(r: Records<'_>, definition: u32, model: u32) {
        props::create(r, &Host, Request::Mission { definition }, model, u32::MAX);
    }
}

impl Services for Loader {
    fn effect(&self, r: Records<'_>, definition: u32, bytes: u32, bank: u32) -> bool {
        crate::effects_ffi::world(r).register(definition, bytes, bank)
    }
    fn aggregate(&self, r: Records<'_>, definition: u32) -> bool {
        crate::effects_ffi::world(r).register_aggregate(definition)
    }
    fn find(&self, r: Records<'_>, tag: u32, id: u32) -> u32 {
        targets::find(r, tag, id)
    }
    fn prop(&self, r: Records<'_>, definition: u32, model: u32) {
        targets::prop(r, definition, model)
    }
    fn sprite(&self, r: Records<'_>, definition: u32) {
        targets::sprite(r, definition)
    }
}

pub(crate) fn effects(r: Records<'_>, item: u32) -> bool {
    if setup::effects(r, item, &Loader).is_some() {
        storage::release(item);
        return true;
    }
    reject(r, item, "effect batch", "invalid definition")
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_load_effect_batch(item: u32) -> i32 {
    super::with_records(|r| effects(r, item).into())
}
