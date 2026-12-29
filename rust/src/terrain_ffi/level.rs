//! The desktop texture cache is scoped to one map. Portable fixtures
//! run the same ownership transitions with no graphics context.
use crate::{
    catalogue_ffi::definitions::reject,
    pool::Route,
    pool_ffi::storage,
    records::Records,
    terrain::level::{self, GridError},
};

use crate::render_ffi::atlas::reset as reset_textures;

fn allocate(bytes: u32) -> u32 {
    storage::allocate(bytes, Route::Low)
}

pub(crate) fn begin(r: Records<'_>) {
    reset_textures();
    level::begin(r, allocate);
}

pub(crate) fn end(r: Records<'_>) {
    reset_textures();
    level::end(r, storage::release);
}

pub(crate) fn grid(r: Records<'_>, item: u32) -> bool {
    let reason = match level::install(r, item, allocate, storage::release) {
        Ok(()) => return true,
        Err(GridError::Chunks) => "invalid chunk length",
        Err(GridError::Missing) => "missing grid",
        Err(GridError::Dimensions) => "invalid dimensions or truncated grid",
        Err(GridError::Section) => "section outside directory",
        Err(GridError::Storage) => "cannot allocate spatial indices",
    };
    reject(r, item, "grid", reason)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_begin_level_terrain() {
    crate::catalogue_ffi::with_records(begin)
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_end_level_terrain() {
    crate::catalogue_ffi::with_records(end)
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_load_level_grid(item: u32) -> i32 {
    crate::catalogue_ffi::with_records(|r| grid(r, item).into())
}

pub(crate) fn section(r: Records<'_>, item: u32) -> bool {
    use crate::terrain::sections::{self, Error};
    let reason = match sections::install(r, item) {
        Ok(()) => return true,
        Err(Error::Directory) => "invalid section directory",
        Err(Error::Data) => "empty or truncated section",
        Err(Error::Grids) => "invalid light grid count",
        Err(Error::Header) => "short chunk header",
        Err(Error::Length) => "invalid chunk length",
        Err(Error::Cells) => "invalid cell tables",
        Err(Error::Animations) => "invalid section animations",
        Err(Error::Light) => "invalid section light",
        Err(Error::Missing) => "missing section",
    };
    reject(r, item, "section", reason)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_load_level_section(item: u32) -> i32 {
    crate::catalogue_ffi::with_records(|r| section(r, item).into())
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_tick_materials(elapsed: u32) {
    crate::catalogue_ffi::with_records(|r| crate::catalogue::channels::tick_materials(r, elapsed));
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_tick_surfaces(elapsed: u32) {
    crate::catalogue_ffi::with_records(|r| crate::catalogue::channels::tick_surfaces(r, elapsed));
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_terrain_section_effects(section: u32) {
    crate::catalogue_ffi::with_records(|r| crate::terrain::lighting::select(r, section));
}
