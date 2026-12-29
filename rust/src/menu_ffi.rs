//! Menu entry points run on the game thread. No display, input or
//! session borrow crosses a dialog, bitmap operation or event pump.
use crate::{
    audio_ffi as audio,
    config::Directory,
    config_ffi as config, frontend_ffi as frontend,
    input::window::MENU_ACTIVE,
    input_ffi,
    mainmenu::{CARD, layout},
    menu::{self, Briefing, Front, Menu, Request, SAVE_EFFECTS, SAVE_MUSIC},
    mixer_ffi::fc_play_menu_sound,
    records::Records,
    render::display::{self, FULL, GLIDE, THRASH},
    render_ffi::{bitmap, display as screen},
    sdl_ffi, video_ffi,
};
use core::ffi::c_char;

use crate::menu::RESTORE;
const BAR: u32 = 0x499ac0;

unsafe extern "C" {
    fn fc_monotonic_us() -> u64;
}

struct Host;

fn name(r: Records<'_>, key: u32) -> *const c_char {
    if key == 0 {
        core::ptr::null()
    } else {
        r.host_buffer(key, 1).cast()
    }
}

impl Front for Host {
    fn image(&self, r: Records<'_>, index: u32) -> u32 {
        bitmap::at(r, r.u32(layout::ATLAS), index)
    }
    fn draw(&self, r: Records<'_>, image: u32, [x, y]: [i32; 2]) {
        bitmap::draw(r, image, x, y, 0);
    }
    fn return_to_menu(&self) {
        // SAFETY: the session observes the transition before the active test.
        crate::lifecycle::menu();
    }
    fn sound(&self, sample: u32) {
        fc_play_menu_sound(sample);
    }
    fn blocked(&self, button: u32) -> bool {
        frontend::blocked(button)
    }
    fn confirm(&self, r: Records<'_>, quit: bool) -> bool {
        frontend::confirm(r, quit)
    }
    fn slots(&self, r: Records<'_>, load: bool) -> bool {
        frontend::slots(r, load)
    }
    fn custom_cycle(&self, r: Records<'_>) -> bool {
        frontend::cycle(r)
    }
    fn open(&self, r: Records<'_>, request: Request) {
        let offset = || if r.u8(FULL) != 0 { 60 } else { 64 };
        // SAFETY: game data owns the clip names throughout each request.
        // None of the synchronous dialogs retain a borrowed menu record.
        unsafe {
            match request {
                Request::Reset => config::progress(r, false),
                Request::Network(host) => frontend::network(host),
                Request::Settings => frontend::edit_preferences(),
                Request::Help => {
                    crate::lifecycle::help(0);
                    let clip = if r.u8(menu::MODE) == 1 {
                        c"cwrules.mpg"
                    } else {
                        c"multibrf.mpg"
                    };
                    video_ffi::fc_movie_request(clip.as_ptr(), offset(), 30, 512, 288);
                }
                Request::Movie(key) => {
                    video_ffi::fc_movie_request(name(r, key), offset(), 30, 512, 288)
                }
                Request::Outro(mission) => {
                    screen::fill(r, 0);
                    video_ffi::fc_movie_request(name(r, r.u32(mission + 12)), 0, 41, 640, 398);
                }
            }
        }
    }
}

impl Briefing for Host {
    fn start_ok(&self, r: Records<'_>, continuation: bool) -> bool {
        frontend::start_ok(r, continuation)
    }
    fn path(&self, r: Records<'_>, name: u32) -> u32 {
        config::mission(r, name)
    }
    fn load_card(&self, r: Records<'_>, name: u32) -> u32 {
        bitmap::load(r, Directory::Missions.data(r, name))
    }
    fn show_card(&self, r: Records<'_>) {
        draw_card(r, r.u32(CARD));
        progress(r, 0);
    }
    fn setup(&self, r: Records<'_>, [w, h]: [u32; 2]) {
        screen::setup(r, w, h, r.u8(FULL), 1);
    }
    fn status(&self, r: Records<'_>) -> bool {
        display::status(r) != 0
    }
    fn exit(&self, r: Records<'_>) {
        crate::startup_ffi::exit(r, u32::MAX)
    }
}

pub(crate) fn init(r: Records<'_>) {
    config::progress(r, true);
    r.set_u32(layout::ATLAS, bitmap::load_list(r, 0x488c80));
    if r.u32(layout::ATLAS) != 0 {
        Menu::new(r, &Host).defaults();
    }
}

pub(crate) fn hardware(r: Records<'_>) -> bool {
    r.u8(GLIDE) != 0 || r.u8(THRASH) != 0
}

pub(crate) fn discard_loading_card(r: Records<'_>) -> bool {
    let Some(image) = menu::take_loading_card(r) else {
        return false;
    };
    bitmap::release(r, image);
    true
}

pub(crate) fn close(r: Records<'_>) -> bool {
    if discard_loading_card(r) {
        screen::fill(r, 0);
    }
    // Reread the hardware choices after the first device transition.
    if hardware(r) && Host.status(r) {
        frontend::explain(2);
        return false;
    }
    if hardware(r) || screen::select(r, r.u8(RESTORE)) {
        return true;
    }
    frontend::explain(1);
    false
}

pub(crate) fn release(r: Records<'_>) {
    config::levels(r);
    let atlas = r.u32(layout::ATLAS);
    if atlas != 0 {
        bitmap::free_list(r, atlas);
    }
    discard_loading_card(r);
}

pub(crate) fn draw_card(r: Records<'_>, card: u32) {
    if card != 0 {
        bitmap::draw(r, card, 0, 0, 0);
    }
    let frame = Host.image(r, 176);
    if frame != 0 {
        bitmap::draw(r, frame, 216, 270, 0);
    }
}
pub(crate) fn draw_progress(r: Records<'_>) {
    let image = Host.image(r, 177);
    if image != 0 && r.u32(BAR) != 0 {
        bitmap::draw(r, image, 220, 274, r.u32(BAR) as i32);
    }
}
pub(crate) fn progress(r: Records<'_>, pixels: u32) {
    // SAFETY: publish before painting. Recording observes this exact value.
    crate::lifecycle::loading_bar(pixels);
    r.set_u32(BAR, pixels);
    draw_progress(r);
}

pub(crate) fn mission_result(r: Records<'_>) -> bool {
    // SAFETY: the session may replace the active visit before the result.
    crate::lifecycle::result();
    Menu::new(r, &Host).result()
}

pub(crate) fn restore(r: Records<'_>) {
    Menu::new(r, &Host).restore();
}
pub(crate) fn commit_gear(r: Records<'_>, player: u32) {
    Menu::new(r, &Host).commit_gear(player);
}
pub(crate) fn redraw(r: Records<'_>) {
    Menu::new(r, &Host).redraw();
}
pub(crate) fn motion(r: Records<'_>, x: i32, y: i32) {
    #[cfg(not(feature = "module-tests"))]
    if crate::lan_ffi::reserved() {
        return;
    }
    Menu::new(r, &Host).motion(x, y);
}
pub(crate) fn button(r: Records<'_>, button: u32, down: bool) {
    #[cfg(not(feature = "module-tests"))]
    if crate::lan_ffi::reserved() {
        return;
    }
    Menu::new(r, &Host).button(button, down);
}

pub(crate) fn run(r: Records<'_>) -> u32 {
    let menu = Menu::new(r, &Host);
    // Only actual entry to setup abandons a launch. A redraw can happen
    // while the same archive is still loading.
    crate::lifecycle::cancel_launch(r);
    #[cfg(not(feature = "module-tests"))]
    let issue = crate::lan_ffi::visit::restore(r);
    menu.restore_progress();
    audio::end();
    r.set_u8(RESTORE, r.u8(FULL));
    r.set_u8(MENU_ACTIVE, 1);
    if hardware(r) && Host.status(r) {
        Host.exit(r);
    }
    menu.resize();
    menu.redraw();
    #[cfg(not(feature = "module-tests"))]
    crate::lan_ffi::visit::report(issue);
    // SAFETY: the host owns monotonic samples and the frontend wait policy.
    let action = menu::clock::wait(
        r,
        || unsafe { (fc_monotonic_us() / 1000) as u32 },
        || input_ffi::window::process(r),
        |elapsed| {
            #[cfg(feature = "module-tests")]
            return menu.action(elapsed);
            #[cfg(not(feature = "module-tests"))]
            crate::lan_ffi::visit::action(r, || menu.action(elapsed))
        },
        crate::clock_ffi::wait_frontend,
    );
    r.set_u8(MENU_ACTIVE, 0);
    sdl_ffi::delay(500);
    fc_play_menu_sound(0);
    audio::begin();
    // SAFETY: check the display selected by the menu before restoring audio.
    crate::lifecycle::check_format();
    audio::fc_set_effects_volume(r.u8(SAVE_EFFECTS).into());
    audio::fc_set_music_volume(r.u8(SAVE_MUSIC).into());
    audio::set_movie_volume(r.u8(SAVE_EFFECTS + 2).into());
    action
}
