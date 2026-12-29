//! Test-only C entry points and observers. Production dependency reports
//! must exclude this module and all of its children.
pub mod audio;
pub mod camera;
pub mod clips;
pub mod contacts;
pub mod effects;
pub mod factory;
pub mod flight;
pub mod frontend;
pub mod generators;
pub mod hud;
pub mod launch;
pub mod line;
pub mod mainmenu;
pub mod messages;
pub mod mounts;
pub mod player;
pub mod pose;
pub mod projectile;
pub mod props;
pub mod random;
pub mod receivers;
pub mod record_pool;
pub mod regions;
pub mod ribbon;
pub mod routes;
pub mod scene;
pub mod scripts;
pub mod setup;
pub mod shots;
pub mod spawns;
pub mod sprites;
pub mod storage;
pub mod stream;
pub mod targeting;
pub mod tick;
pub mod vitals;
pub mod wreckage;

/// Test maps allocate the table themselves. Use the same packed values
/// as a mission load without giving the fixture a second allocator.
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_build_norm_table(table: *mut u16) {
    // SAFETY: the map fixture has reserved all 1024 writable entries.
    let words =
        unsafe { core::slice::from_raw_parts_mut(table, crate::geometry::ENTRIES as usize) };
    for (dest, word) in words.iter_mut().zip(crate::geometry::root_words()) {
        *dest = word;
    }
}
