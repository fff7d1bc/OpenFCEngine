//! Catalog setup runs on the mission thread. Successful orders retain
//! their descriptor. All other outcomes transfer or release it here.

use super::setup::Loader;
use crate::{
    actors::{Actor, factory::Setup, orders},
    actors_ffi,
    catalogue::{
        admission::{self, Admission, Rejection},
        definitions::ActorResource,
    },
    pool_ffi::storage,
    random,
    records::Records,
};

impl Admission for Loader {
    fn build_field(&self, r: Records<'_>) -> bool {
        #[cfg(not(feature = "module-tests"))]
        return crate::terrain::flight::build(r, storage::allocate, storage::release);
        #[cfg(feature = "module-tests")]
        return crate::module_tests::setup::field(r);
    }
    fn install(&self, r: Records<'_>, class: u32, actor: &ActorResource) -> bool {
        #[cfg(not(feature = "module-tests"))]
        return crate::catalogue::setup::dispatch(r, class, actor, self);
        #[cfg(feature = "module-tests")]
        return crate::module_tests::setup::specialize(r, class, actor);
    }
    fn create(&self, r: Records<'_>, setup: &Setup) -> Actor {
        actors_ffi::create_setup(r, setup).expect("catalogue supplied a runtime child handler")
    }
}

pub(crate) fn reject(r: Records<'_>, item: u32, kind: &str, reason: &str) -> bool {
    let id = r.u32(item + crate::catalogue::descriptors::ID);
    crate::log!("Cannot load mission {kind} {id} ({reason})");
    storage::release(item);
    false
}

pub(crate) fn admit(r: Records<'_>, item: u32) -> bool {
    let reason = match admission::admit(r, item, &Loader) {
        Ok(()) => {
            storage::release(item);
            return true;
        }
        Err(Rejection::Field) => "invalid flight field",
        Err(Rejection::Chunks) => "invalid actor chunks",
        Err(Rejection::References) => "missing reference table",
        Err(Rejection::Prop) => "invalid prop or missing model",
        Err(Rejection::Data) => "invalid setup data",
    };
    reject(r, item, "actor", reason)
}

pub(crate) fn template(r: Records<'_>, item: u32) -> bool {
    if orders::templates::install(r, item, random::primary).is_some() {
        return true;
    }
    reject(r, item, "actor", "incomplete template")
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_setup_actor(item: u32) -> i32 {
    super::with_records(|r| admit(r, item).into())
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_load_actor_template(item: u32) -> i32 {
    super::with_records(|r| template(r, item).into())
}

pub(crate) fn model(r: Records<'_>, item: u32) -> bool {
    use crate::catalogue::{
        descriptors,
        models::{self, Error},
    };
    // The first complete model wins, even if a duplicate is malformed.
    if descriptors::matching(r, item) != 0 {
        storage::release(item);
        return true;
    }
    let reason = match models::install(r, item) {
        Ok(()) => return true,
        Err(Error::Data) => "empty or truncated data",
        Err(Error::Header) => "short chunk header",
        Err(Error::Length) => "invalid chunk length",
        Err(Error::Bank) => "invalid geometry bank",
        Err(Error::References) => "short geometry references",
        Err(Error::Geometry) => "short geometry block",
        Err(Error::Storage) => "missing geometry storage",
        Err(Error::Model) => "short model header",
        Err(Error::Boxes) => "short bounds",
        Err(Error::Channels) => "invalid material channels",
        Err(Error::Required) => "missing required chunk",
        Err(Error::Articulated) => "invalid articulated model data",
        Err(Error::Table) => "invalid geometry table",
        Err(Error::Material) => "invalid material record",
        Err(Error::Sheet) => "invalid material sheet",
        Err(Error::Palette) => "invalid palette key",
        Err(Error::Commands) => "short command list",
    };
    reject(r, item, "model", reason)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_load_model(item: u32) -> i32 {
    super::with_records(|r| model(r, item).into())
}
