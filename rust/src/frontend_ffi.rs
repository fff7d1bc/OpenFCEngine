//! Frontend operations run on the game thread. Release UI state before
//! showing panels or pumping events, both of which may re-enter the menu.
use crate::{
    exclusive::State,
    frontend::{self, Setup},
    panel::{self, Panel, Text},
    profile::{self, Error, Result, record::Kind, settings::Value},
    profile_ffi::Store,
    records::{Records, enter},
    render::output::Pixels,
};
use core::ffi::{CStr, c_char};

#[cfg(not(feature = "module-tests"))]
pub(crate) mod desktop;
#[cfg(feature = "module-tests")]
use crate::module_tests::frontend::desktop;
#[cfg(not(feature = "module-tests"))]
mod address;
mod editor;
#[cfg(not(feature = "module-tests"))]
pub(crate) mod network;
pub(crate) mod pause;
pub(crate) mod preferences;
#[cfg(not(feature = "module-tests"))]
use crate::capture_ffi::active as recording;
#[cfg(feature = "module-tests")]
use crate::module_tests::frontend::recording;
use preferences::restore_camera;
use recording::policy;

pub(crate) mod slots;
pub(crate) mod visit;
pub(crate) use visit::{Movie, guide, movie, visit};
pub(crate) type Driver = Option<extern "C" fn() -> i32>;
pub(crate) use slots::{blocked, cycle, slots, start_ok};

struct Ui {
    automatic: bool,
    ordinary: Option<Store>,
    developer: Option<Store>,
    setup: Setup,
    drive: Driver,
    captures: Option<alloc::ffi::CString>,
    help: Option<&'static [u8]>,
    mission: Text<56>,
    settings: preferences::Settings,
}
static UI: State<Ui> = State::new(Ui {
    automatic: false,
    ordinary: None,
    developer: None,
    setup: Setup::new(),
    drive: None,
    captures: None,
    help: None,
    mission: Text::EMPTY,
    settings: preferences::Settings::NEW,
});

fn ui<T>(f: impl FnOnce(&mut Ui) -> T) -> T {
    UI.try_with(f).expect("recursive frontend operation")
}

#[cfg(not(feature = "module-tests"))]
pub(crate) fn setup<T>(f: impl FnOnce(&mut Setup) -> T) -> T {
    ui(|u| f(&mut u.setup))
}

fn automatic() -> bool {
    ui(|u| u.automatic)
}

fn store<T>(developer: bool, f: impl FnOnce(&Store) -> Result<T>) -> Result<T> {
    ui(|u| {
        let target = if developer { &u.developer } else { &u.ordinary };
        f(target.as_ref().ok_or(Error::Io)?)
    })
}

fn read(kind: Kind) -> Result<Value> {
    store(false, |s| profile::read(s, kind))
}

fn write(value: Value) -> Result {
    store(false, |s| profile::write(s, value))
}

fn open_profiles(automatic: bool) {
    let ordinary = Store::open(false).ok();
    let developer = Store::open(true).ok();
    fn label(s: &Option<Store>) -> &str {
        s.as_ref()
            .and_then(|store| CStr::from_bytes_until_nul(&store.path).ok())
            .and_then(|path| text(path).rsplit('/').next())
            .unwrap_or("unavailable")
    }
    crate::log!(
        "profile main={} developer={}",
        label(&ordinary),
        label(&developer)
    );
    ui(|u| {
        u.automatic = automatic;
        u.ordinary = ordinary;
        u.developer = developer;
    });
}

fn records<T>(f: impl for<'a> FnOnce(Records<'a>) -> T) -> T {
    // SAFETY: all entry points run synchronously on the game thread.
    unsafe { enter(f) }
}

fn text(s: &CStr) -> &str {
    s.to_str().unwrap_or("?")
}

fn choose(mut panel: Panel<'_>) -> i32 {
    loop {
        let action = panel::show(&mut panel);
        if action < panel::REVERSE {
            return action;
        }
    }
}

pub(crate) fn notice(title: &CStr, body: &CStr) {
    choose(Panel::new(title, body, &[c"OK"]));
}

fn prompt(title: &CStr, body: &CStr, yes: &CStr) -> bool {
    let mut panel = Panel::new(title, body, &[yes, c"CANCEL"]);
    panel.focus = 1;
    choose(panel) == 0
}

pub(crate) fn confirm(r: Records<'_>, quit: bool) -> bool {
    let (title, body, accept, log) = if quit {
        (
            c"Quit FutureCop",
            c"EXIT FUTURE COP?",
            c"QUIT",
            "Exit Future Cop?",
        )
    } else {
        (
            c"New Game",
            c"RESET SETUP? THEN CHOOSE START TO PLAY.",
            c"NEW GAME",
            "Start a new game from the beginning?",
        )
    };
    crate::log!("[MessageBox] {}: {}", text(title), log);
    let ok = frontend::accepted(quit, automatic(), || prompt(title, body, accept));
    if ok && !quit {
        slots::restore(r, false);
        ui(|u| u.setup.select(r, false));
    }
    crate::log!("message result={}", if ok { 6 } else { 7 });
    ok
}

pub(crate) fn explain(reason: i32) {
    let (title, body) = match reason {
        0 => (c"Help", c"Mission missing."),
        1 => (
            c"Display",
            c"Display failed. Try a smaller size or windowed mode.",
        ),
        2 => (c"3D display", c"3D mode failed. Try a lower resolution."),
        3 => (c"Load", c"Progress loaded."),
        4 => (c"Save", c"Progress saved."),
        _ => return,
    };
    crate::log!("[MessageBox] {}: {}", text(title), text(body));
    if !automatic() {
        notice(title, body);
    }
    crate::log!("message result=1");
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_assisted_progress() -> i32 {
    ui(|u| u.setup.assisted.into())
}

/// Wait for the first drawn board. A mission can enter the results phase
/// one presentation before its statistics and winner are available.
pub(crate) fn show_results(r: Records<'_>, won: bool) {
    use crate::input_ffi::{session, with};
    use frontend::{controls::Keyboard, results::Buttons};

    if !session::current().read(r).results(r) || with(|d| d.results.is_some()) {
        return;
    }
    let keys = Keyboard::read(r, r.u32(crate::actors::PLAYER_COUNT) == 2);
    let custom = slots::chooser::fc_custom_active() != 0;
    with(|d| d.results = Buttons::new(&keys, won, custom));
}

pub(crate) fn network(host: bool) {
    crate::log!("frontend dialog={}", if host { 168 } else { 167 });
    #[cfg(not(feature = "module-tests"))]
    if !automatic() && !crate::lan_ffi::reserved() {
        if slots::chooser::fc_custom_active() != 0 {
            notice(
                c"NETWORK PLAY",
                c"RETURN TO A STANDARD MAP FIRST.\nLAN PLAY USES ORIGINAL PRECINCT ASSAULT MAPS.",
            );
        } else {
            network::open();
        }
    }
}

pub(crate) fn mission() -> Text<56> {
    ui(|u| u.mission)
}

pub(crate) fn register(automatic: bool, drive: Driver, logs: Option<&CStr>, build: &CStr) {
    ui(|u| {
        u.drive = drive;
        u.captures = logs.map(alloc::ffi::CString::from);
    });
    open_profiles(automatic);
    if let Ok(Value::Recording(policy)) = read(Kind::Recording) {
        recording::configure(policy);
    }
    restore_camera();
    let path = logs.map_or(core::ptr::null(), CStr::as_ptr);
    // SAFETY: both directories and the build title are copied before return.
    unsafe {
        crate::mainmenu_ffi::fc_mainmenu_init(path);
        crate::panel_ffi::fc_panel_start(logs.is_some().into(), drive, path, build.as_ptr());
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_register_ui(
    automated: i32,
    input: Driver,
    logs: *const c_char,
    build: *const c_char,
) {
    // SAFETY: boot lends terminated strings for registration only.
    let logs = (!logs.is_null()).then(|| unsafe { CStr::from_ptr(logs) });
    register(automated != 0, input, logs, unsafe {
        CStr::from_ptr(build)
    });
}

#[repr(C)]
pub(crate) struct Sizes {
    pub driver: *const c_char,
    pub hd: i32,
    pub game: Pixels,
    pub view: Pixels,
}
#[cfg(not(feature = "module-tests"))]
pub(crate) fn window_record() -> Option<profile::settings::Window> {
    ui(|u| u.ordinary.as_ref().and_then(Store::window))
}
#[cfg(not(feature = "module-tests"))]
pub(crate) fn save_window(rect: profile::settings::Window) -> bool {
    ui(|u| u.ordinary.as_ref().is_some_and(|s| s.save_window(rect)))
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_test_appearance"))]
pub(crate) extern "C" fn appearance() -> i32 {
    ui(|u| u.settings.look)
}

pub(crate) fn edit_preferences() {
    crate::log!("frontend dialog=101");
    if !automatic() {
        editor::preferences(false)
    }
}
fn ascii(bytes: &[u8]) -> &str {
    core::str::from_utf8(bytes).unwrap_or("?")
}
