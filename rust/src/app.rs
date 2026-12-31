//! One application per process. Allocate playback and probe data at
//! startup, then borrow only short snapshots inside the SDL callbacks.
use crate::{
    config_ffi, defaults_ffi, frontend_ffi as frontend,
    input_ffi::{self, focus, pad},
    lifecycle,
    maps_ffi::chooser,
    mixer_ffi,
    render_ffi::{presentation as scene, wide},
    replay_ffi::reader::visit as tape,
    sdl_ffi::{self, callbacks, screen, window},
    session_ffi as timing, startup_ffi,
    viewer::session as viewer,
};
use alloc::ffi::CString;
use core::{
    ffi::{CStr, c_char},
    ptr,
    sync::atomic::{AtomicBool, AtomicU32, Ordering::Relaxed},
};

mod present;
mod probe;
pub(crate) use present::{frame, sample_picture};
pub(crate) use probe::{abort_pause, directory as probe_directory, replay, tracing};

static START: AtomicU32 = AtomicU32::new(0);
static PROBE: AtomicBool = AtomicBool::new(false);
static PANEL_TEST: AtomicBool = AtomicBool::new(false);
static EXPIRED: AtomicBool = AtomicBool::new(false);
static POLLS: AtomicU32 = AtomicU32::new(0);
static FRAMES: AtomicU32 = AtomicU32::new(0);
static ENGINE: crate::exclusive::State<[u8; 65]> = crate::exclusive::State::new([0; 65]);

pub(crate) fn identity() -> [u8; 65] {
    ENGINE.try_with(|v| *v).unwrap()
}
pub(crate) fn start() -> u32 {
    START.load(Relaxed)
}
pub(crate) fn elapsed() -> u32 {
    (sdl_ffi::ticks() as u32).wrapping_sub(start())
}
pub(crate) fn probe() -> bool {
    PROBE.load(Relaxed)
}
pub(crate) fn panel_test() -> bool {
    PANEL_TEST.load(Relaxed)
}
pub(crate) fn expired() -> bool {
    EXPIRED.load(Relaxed)
}

unsafe extern "C" {
    fn SDL_SetMainReady();
    fn exit(code: i32) -> !;
    fn fc_player_fatal(format: *const c_char, ...) -> !;
}

pub(crate) fn fatal(reason: &'static CStr) -> ! {
    // SAFETY: the format and the supplied message are permanent strings.
    unsafe { fc_player_fatal(c"%s".as_ptr(), reason.as_ptr()) }
}

pub(crate) fn poll() {
    POLLS.fetch_add(1, Relaxed);
    input_ffi::session::fc_poll_input();
    if viewer::watching() {
        // Hotplug is serviced above. Only the viewer consumes the physical
        // controls while the mission follows the recorded commands.
        viewer::fc_watch_poll(tape::tick());
        tape::drive(elapsed(), FRAMES.load(Relaxed));
        return;
    }
    if !probe() {
        return;
    }
    let now = elapsed();
    if tape::replaying() {
        tape::drive(now, FRAMES.load(Relaxed));
    } else {
        probe::drive(now);
    }
    if !expired() && now > probe::deadline() && input_ffi::fc_desktop_active() != 0 {
        crate::log!("closing via WM_CLOSE");
        EXPIRED.store(true, Relaxed);
        input_ffi::fc_post_close();
    }
}

extern "C" fn modal() -> i32 {
    let ms = elapsed();
    if ms > probe::deadline() {
        crate::log!("modal deadline expired");
        return 0;
    }
    // A modal panel owns the event pump. Inject only the next commands.
    probe::drive(ms);
    1
}

fn close() {
    focus::fc_input_stop();
    mixer_ffi::fc_audio_shutdown();
    frontend::desktop::close();
    scene::fc_scene_close();
    wide::fc_wide_close();
    pad::shutdown();
    chooser::fc_custom_leave();
    // SAFETY: disconnect the window before SDL destroys it.
    unsafe {
        window::fc_bind_game_window(ptr::null_mut());
    }
    screen::device::fc_screen_close();
}

fn finish(code: i32) {
    lifecycle::shutdown(code);
    close();
    timing::fc_timing_summary();
    // A close can bypass the mission sweep. Release pilots before pages.
    crate::bindings::fc_rs_players_shutdown();
    crate::records::storage::end();
    crate::log!(
        "exit={code} elapsed={} frames={} polls={} close={}",
        elapsed(),
        FRAMES.load(Relaxed),
        POLLS.load(Relaxed),
        expired() as u8
    );
}

pub(crate) fn terminate(code: i32) -> ! {
    finish(code);
    // SAFETY: the process owner has closed the recorder, devices and world.
    unsafe { exit(code) }
}

#[cfg(windows)]
fn controllers() {
    unsafe extern "C" {
        fn SDL_GetHintBoolean(name: *const c_char, fallback: bool) -> bool;
    }
    let wine = sdl_ffi::gamepad::prepare_drivers();
    // SAFETY: query a static key before SDL starts controller discovery.
    let wgi = unsafe { SDL_GetHintBoolean(c"SDL_JOYSTICK_WGI".as_ptr(), false) };
    crate::log!(
        "controller platform={} wgi={}",
        if wine { "wine" } else { "windows" },
        wgi as u8
    );
}

fn run(args: &[&CStr], title: &CStr) -> i32 {
    let (probe, source) = match args {
        [] => (false, None),
        [flag] if *flag == c"--probe" => (true, None),
        [flag, token] if *flag == c"--watch" => (false, Some(tape::Source::Viewer(token))),
        [flag, first, tail @ ..] if *flag == c"--replay" && tail.len() <= 1 => (
            true,
            Some(tape::Source::Compare {
                first,
                next: tail.first().copied(),
            }),
        ),
        _ => return 64,
    };
    PROBE.store(probe, Relaxed);
    let mut sha = [0; 65];
    if !crate::stock_ffi::launch::init(probe, &mut sha) {
        return 66;
    }
    ENGINE.try_with(|v| *v = sha).unwrap();
    let engine = CStr::from_bytes_until_nul(&sha).expect("engine identity");
    let watch = matches!(source, Some(tape::Source::Viewer(_)));
    let replay = source.is_some();
    if let Some(source) = source
        && !tape::attach(source)
    {
        return 65;
    }
    crate::capture_ffi::active::fc_record_launch(replay, probe && probe::forced());
    crate::log!("OpenFCEngine. probe={}, software RGB565.", probe as u8);
    // SAFETY: SDL_main has supplied the arguments on the process main thread.
    unsafe {
        SDL_SetMainReady();
    }
    #[cfg(windows)]
    controllers();
    START.store(sdl_ffi::ticks() as u32, Relaxed);
    let logs: Option<CString> = if probe {
        match probe::configure(replay) {
            Some(dir) => Some(dir),
            None => return 64,
        }
    } else {
        None
    };
    let hidden = probe && !probe::window();
    let panel = probe && !hidden && probe::menus();
    PANEL_TEST.store(panel, Relaxed);
    callbacks::startup();
    if probe {
        mixer_ffi::fc_audio_instrument();
    }
    let driver: frontend::Driver = if probe { Some(modal) } else { None };
    frontend::register(
        watch || (probe && !panel),
        driver,
        logs.as_deref().filter(|_| panel && probe::capturing()),
        title,
    );
    frontend::preferences::video(probe, logs.as_deref());
    config_ffi::reset();
    callbacks::renderer();
    // SAFETY: screen open only borrows the title during window creation.
    if unsafe { screen::device::fc_screen_open(title.as_ptr(), hidden.into()) } != 0 {
        tape::shutdown();
        return 65;
    }
    let window = if hidden {
        ptr::null_mut()
    } else {
        screen::fc_screen_window()
    };
    // SAFETY: retain the open window until close() detaches it.
    unsafe {
        window::fc_bind_game_window(window);
    }
    callbacks::install_play();
    // SAFETY: open copies the key. Probes must not read or publish a
    // player's cached textures.
    unsafe {
        scene::fc_scene_open(if probe { ptr::null() } else { engine.as_ptr() });
    }
    frontend::desktop::restore();
    if !hidden {
        let result = pad::initialize(window);
        if result != 0 {
            crate::log!(
                "controller enabled={} connected={}",
                (result > 0) as u8,
                pad::connected() as u8
            );
        }
    }
    if defaults_ffi::fc_compiled_boot() == 0 {
        crate::log!("compiled startup failed");
        tape::shutdown();
        close();
        return 66;
    }
    focus::fc_input_start();
    let result = startup_ffi::fc_game_run();
    finish(result);
    result
}

/// The SDL entry point passes argv and a permanent build title. Reject
/// unknown options before opening a file or creating a window.
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_game_main(
    argc: i32,
    argv: *const *const c_char,
    title: *const c_char,
) -> i32 {
    if !(1..=4).contains(&argc) || argv.is_null() || title.is_null() {
        return 64;
    }
    let mut args = [c""; 3];
    let given = &mut args[..argc as usize - 1];
    // SAFETY: argc bounds these main-thread arguments, valid until return.
    for (i, dest) in given.iter_mut().enumerate() {
        let ptr = unsafe { *argv.add(i + 1) };
        if ptr.is_null() {
            return 64;
        }
        *dest = unsafe { CStr::from_ptr(ptr) };
    }
    run(given, unsafe { CStr::from_ptr(title) })
}
