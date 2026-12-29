//! Start one desktop session on the game thread. The window pump may
//! request an exit from inside any menu, splash or display operation.
use crate::{
    audio_ffi as audio,
    config::Directory,
    config_ffi as config, heap_ffi,
    input::window::MENU_ACTIVE,
    input_ffi::{self, window},
    mainmenu::{CARD, layout::ATLAS},
    menu_ffi as menu,
    mission::phase,
    mission_ffi::flow,
    pool_ffi,
    records::{Records, enter},
    render::display::{self, GLIDE},
    render_ffi::{bitmap, display as screen, software},
    startup::{self, CLOSING, Cleanup, Redraw},
    stream_ffi::{reader, worker},
    video_ffi,
};
use core::ffi::CStr;

const SPLASH: u32 = 0x48c8a0;
const DEVICE: u32 = 0x511f94;
static CLEANUP: Cleanup = Cleanup::idle();

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_exit_player(code: i32) -> !;
}

pub(crate) fn redraw(r: Records<'_>) {
    screen::bars(r);
    match startup::redraw(r) {
        Redraw::Card(card) => {
            menu::draw_card(r, card);
            menu::draw_progress(r);
        }
        Redraw::Picture(index) => {
            let image = bitmap::at(r, r.u32(ATLAS), index);
            bitmap::draw(r, image, 0, 0, 0);
        }
        Redraw::Menu => menu::redraw(r),
        Redraw::Clear => screen::fill(r, 0),
    }
}

pub(crate) fn splash(r: Records<'_>) {
    let path = Directory::Missions.data(r, SPLASH);
    let image = bitmap::load(r, path);
    r.set_u32(CARD, image);
    if image != 0 {
        bitmap::draw(r, image, 0, 0, 0);
    }
}

fn resources(r: Records<'_>) -> bool {
    startup::prepare(r);
    worker::start();
    CLEANUP.begin();
    if startup::allocate(r, heap_ffi::allocate) && pool_ffi::begin() {
        return true;
    }
    crate::console::fragment(format_args!("\nNot enough memory to start."));
    false
}

fn movie(clip: &'static CStr) {
    // SAFETY: each startup clip is a static, terminated name.
    unsafe { video_ffi::fc_movie_request(clip.as_ptr(), 0, 41, 640, 398) }
}

fn launch(r: Records<'_>) -> bool {
    r.set_u32(DEVICE, 2);
    config::load(r);
    config::bindings(r);
    startup::software(r);
    config::recovery(true);
    startup::dimensions(r);
    window::initialize(r, 640, 480);
    if screen::start(r) != 0 {
        return false;
    }
    screen::pick_resolution(r);
    window::opening(r, 3000);
    let splash = r.u32(CARD);
    if splash != 0 {
        bitmap::release(r, splash);
    }
    r.set_u32(CARD, 0);
    input_ffi::invalidate();
    software::setup(r);
    startup::defaults(r);
    audio::begin();
    input_ffi::reset_shortcuts();
    menu::init(r);
    screen::fill(r, 0);
    movie(c"ea_logo.mpg");
    true
}

fn close(r: Records<'_>) {
    if let Some(full) = startup::credits(r) {
        screen::setup(r, 640, 480, full, 1);
    }
    screen::fill(r, 0);
    movie(c"credits.mpg");
    r.set_u32(CLOSING, 1);
}

fn cleanup(r: Records<'_>) {
    // Claim cleanup before the first callback. A nested close can now
    // finish the player without releasing any of these records twice.
    if !CLEANUP.take() {
        return;
    }
    #[cfg(not(feature = "module-tests"))]
    crate::lan_ffi::visit::shutdown();
    let closing = r.u32(CLOSING);
    r.set_u8(MENU_ACTIVE, 0);
    if closing != 0 {
        config::recovery(false);
    }
    if menu::hardware(r) {
        display::status(r);
    }
    menu::release(r);
    config::save(r);
    audio::end();
    reader::stop();
    startup::release(r, heap_ffi::release);
    pool_ffi::end();
    screen::close(r);
}

fn finish(r: Records<'_>, code: u32) -> i32 {
    cleanup(r);
    crate::log!("player exit code={}", code);
    code as i32
}

pub(crate) fn exit(r: Records<'_>, code: u32) -> ! {
    let status = finish(r, code);
    #[cfg(not(feature = "module-tests"))]
    crate::app::terminate(status);
    #[cfg(feature = "module-tests")]
    // SAFETY: only the outer player can finalize a recording or leave the process.
    unsafe {
        fc_exit_player(status)
    }
}

pub(crate) fn request_exit(r: Records<'_>) -> ! {
    // SAFETY: the session decides whether the recording may be published.
    let code = crate::lifecycle::request_exit(u32::MAX);
    r.set_u8(MENU_ACTIVE, 0);
    r.set_u32(CLOSING, 1);
    exit(r, code)
}

fn run(r: Records<'_>) -> i32 {
    r.set_u8(GLIDE, 0);
    if resources(r) && launch(r) {
        movie(c"intro.mpg");
        if menu::run(r) != phase::LEAVE {
            startup::missions(
                r,
                |path| flow::visit(r, path),
                || menu::mission_result(r),
                || menu::run(r),
            );
        }
    }
    close(r);
    finish(r, 0)
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_game_run() -> i32 {
    // SAFETY: desktop boot holds the record directory across the full session.
    unsafe { enter(run) }
}
