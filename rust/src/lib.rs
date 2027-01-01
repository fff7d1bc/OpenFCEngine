//! Game logic. Cross-language calls pass fixed-width values. A simulation
//! call can use checked record views, but never borrow across a host callback.
#![cfg_attr(not(test), no_std)]
#![deny(unsafe_op_in_unsafe_fn)]
#![cfg_attr(
    not(test),
    deny(
        dead_code,
        improper_ctypes,
        improper_ctypes_definitions,
        clashing_extern_declarations
    )
)]

extern crate alloc;

// Rust unit tests run without a host. Linked C fixtures replace the
// player's lifecycle, sound and animation hooks with observers.
#[cfg(not(test))]
#[cfg_attr(feature = "module-tests", path = "module_tests/lifecycle.rs")]
mod lifecycle;
#[cfg(all(not(test), feature = "module-tests"))]
mod module_tests;
#[cfg(all(not(test), feature = "module-tests"))]
use module_tests::{audio as sound, clips as playback};
#[cfg(not(any(test, feature = "module-tests")))]
use {animation as playback, audio_ffi as sound};

// Standalone fixtures have no application loop, network session or disk
// recorder. Rust unit tests still exercise the underlying rules.
#[cfg(not(any(test, feature = "module-tests")))]
mod app;
#[cfg(any(test, not(feature = "module-tests")))]
mod capture;
#[cfg(not(any(test, feature = "module-tests")))]
mod capture_ffi;
#[cfg(any(test, not(feature = "module-tests")))]
mod lan;
#[cfg(not(any(test, feature = "module-tests")))]
mod lan_ffi;
#[cfg(not(feature = "module-tests"))]
mod report;
#[cfg(not(any(test, feature = "module-tests")))]
mod report_ffi;
#[cfg(not(feature = "module-tests"))]
mod session;
#[cfg(not(any(test, feature = "module-tests")))]
mod session_ffi;
#[cfg(not(any(test, feature = "module-tests")))]
mod worker_ffi;

mod actors;
#[cfg(not(test))]
mod actors_ffi;
mod allocator;
mod animation;
mod audio;
#[cfg(not(test))]
mod audio_ffi;
#[cfg(not(test))]
mod bindings;
#[cfg(not(test))]
mod browser;
mod camera;
#[cfg(not(test))]
mod camera_ffi;
mod catalogue;
#[cfg(not(test))]
mod catalogue_ffi;
mod cells;
mod clock;
#[cfg(not(test))]
mod clock_ffi;
mod config;
#[cfg(not(test))]
mod config_ffi;
mod console;
mod contacts;
mod damage;
mod defaults;
#[cfg(not(test))]
mod defaults_ffi;
mod developer;
#[cfg(not(test))]
mod developer_ffi;
mod dialogs;
mod effects;
#[cfg(not(test))]
mod effects_ffi;
mod exclusive;
mod file_crc;
mod flight;
mod fragments;
mod frontend;
#[cfg(not(test))]
mod frontend_ffi;
mod game_files;
#[cfg(not(test))]
mod game_files_ffi;
mod geometry;
mod heap;
#[cfg(not(test))]
mod heap_ffi;
mod hud;
mod input;
#[cfg(not(test))]
mod input_ffi;
mod lifetime;
mod mainmenu;
#[cfg(not(test))]
mod mainmenu_ffi;
mod maps;
#[cfg(not(test))]
mod maps_ffi;
mod menu;
#[cfg(not(test))]
mod menu_ffi;
mod mission;
#[cfg(not(test))]
mod mission_ffi;
mod mixer;
#[cfg(not(test))]
mod mixer_ffi;
mod mounts;
mod movement;
#[cfg(not(test))]
mod movement_ffi;
mod observation;
#[cfg(not(test))]
mod observation_ffi;
#[cfg(any(test, windows))]
mod output_path;
#[cfg(all(not(test), windows))]
mod output_path_ffi;
mod panel;
#[cfg(not(test))]
mod panel_ffi;
#[cfg(not(test))]
mod pause_ffi;
#[path = "render_ffi/software/buffers.rs"]
mod pixel_buffers;
#[cfg(not(test))]
mod player;
mod pool;
#[cfg(not(test))]
mod pool_ffi;
mod profile;
#[cfg(not(test))]
mod profile_ffi;
mod random;
mod records;
mod recovery;
mod regions;
mod render;
#[cfg(not(test))]
mod render_ffi;
mod replay;
#[cfg(not(test))]
mod replay_ffi;
#[cfg_attr(
    all(not(test), feature = "module-tests"),
    expect(dead_code, reason = "The recorder has a standalone disk fixture.")
)]
#[path = "replay/names.rs"]
mod replay_names;
#[cfg(any(test, windows))]
mod retention;
#[cfg(all(not(test), windows))]
mod retention_ffi;
mod schedule;
mod scripts;
#[cfg(not(test))]
mod scripts_ffi;
#[cfg(not(test))]
mod sdl_ffi;
mod sound_bank;
#[cfg(not(test))]
mod sound_bank_ffi;
mod sprites;
#[cfg(not(test))]
mod sprites_ffi;
mod startup;
#[cfg(not(test))]
mod startup_ffi;
#[cfg(not(test))]
mod stdio;
mod stock;
#[cfg(not(test))]
mod stock_ffi;
mod stream;
#[cfg(not(test))]
mod stream_ffi;
mod tactical;
mod targeting;
mod terrain;
#[cfg(not(test))]
mod terrain_ffi;
mod video;
#[cfg(not(test))]
mod video_ffi;
#[cfg(not(test))]
#[path = "replay_ffi/viewer.rs"]
mod viewer;
mod vitals;
mod weapons;
#[cfg(not(test))]
mod weapons_ffi;
#[cfg(not(test))]
mod world;

// Some tests need a single file from a host module. Keep these paths
// after their parent modules so rustfmt resolves nested modules there.
#[cfg(all(test, not(feature = "module-tests")))]
#[path = "actors_ffi/call.rs"]
mod call;
#[cfg(test)]
#[path = "render_ffi/camera.rs"]
mod camera_test;
#[cfg(all(not(test), feature = "module-tests"))]
#[path = "replay_ffi/library.rs"]
mod library;
#[cfg(test)]
#[path = "render_ffi/pages.rs"]
mod pages_test;

#[cfg(not(test))]
#[panic_handler]
fn abort_on_panic(info: &core::panic::PanicInfo<'_>) -> ! {
    let cause = info.message();
    if let Some(at) = info.location() {
        log!("Engine panic at {}:{}: {cause}", at.file(), at.line());
    } else {
        log!("Engine panic: {cause}");
    }
    unsafe extern "C" {
        fn abort() -> !;
    }
    // SAFETY: the host C runtime supplies abort. Never unwind through C.
    unsafe { abort() }
}
