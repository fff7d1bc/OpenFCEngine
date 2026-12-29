//! Entry from the game thread, after SDL has delivered a logical event.
//! Apply host requests only after releasing the menu and desktop state.
#[cfg(feature = "module-tests")]
use crate::module_tests::mainmenu as host;
use crate::{
    exclusive::State,
    input::scan::{Modifiers, Scan},
    mainmenu::{
        self, Menu, Point, Scene,
        layout::Use,
        navigation::{self, Chime, Maps, Pointer, Response},
    },
    records::{Records, enter},
    sdl_ffi::monitor,
};
pub(crate) mod paint;
use core::ffi::c_void;
#[cfg(not(feature = "module-tests"))]
use live as host;
pub(crate) use paint::fc_mainmenu_init;

#[cfg(not(feature = "module-tests"))]
mod live {
    use super::*;
    use crate::{input_ffi::with as desktop, mainmenu::Catalogue, maps_ffi::chooser};

    pub(super) use crate::maps_ffi::chooser::{mask, status};
    pub fn row(index: usize) -> Option<([u8; 260], [u32; 260])> {
        let (label, name) = chooser::row(index)?;
        #[cfg(windows)]
        let name = name.map(u32::from);
        Some((label, name))
    }
    pub fn maps() -> Catalogue {
        Catalogue {
            active: chooser::fc_custom_active() != 0,
            count: chooser::fc_custom_count() as usize,
            selected: usize::try_from(chooser::fc_custom_index()).ok(),
        }
    }
    pub fn scan() {
        chooser::fc_custom_scan()
    }
    pub fn select(row: usize) {
        chooser::fc_custom_select(row as i32)
    }
    pub fn held() -> bool {
        desktop(|d| d.bits(1) & 0x80 != 0)
    }
    pub fn position() -> Point {
        let (x, y) = desktop(|d| d.position());
        Point { x, y }
    }
    pub fn hold(down: bool) {
        desktop(|d| d.set_held(1, down))
    }
    pub fn pointer(message: u32, p: Point) {
        desktop(|d| d.pointer(message, p.x, p.y))
    }
    pub fn chime(id: u32) {
        crate::mixer_ffi::fc_play_menu_sound(id);
    }
}

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_panel_active() -> i32;
    #[cfg(feature = "module-tests")]
    fn fc_test_pad_menu_focus(keyboard: i32);
}

static MENU: State<Menu> = State::new(Menu::new());
pub(crate) fn with<T>(f: impl FnOnce(&mut Menu) -> T) -> T {
    MENU.try_with(f).expect("nested menu operation")
}
fn records<T>(f: impl for<'r> FnOnce(Records<'r>) -> T) -> T {
    // SAFETY: the frontend visits installed records on the game thread.
    unsafe { enter(f) }
}
pub(crate) fn modal() -> bool {
    #[cfg(not(feature = "module-tests"))]
    {
        crate::panel_ffi::active()
    }
    #[cfg(feature = "module-tests")]
    // SAFETY: the screen owner reads only the current panel flag.
    unsafe {
        fc_panel_active() != 0
    }
}
pub(crate) fn scene() -> Scene {
    Scene {
        modal: modal(),
        maps: host::maps(),
    }
}

fn apply(out: Response) -> bool {
    if let Some(keys) = out.keyboard {
        #[cfg(not(feature = "module-tests"))]
        crate::input_ffi::pad::menu_focus(keys);
        #[cfg(feature = "module-tests")]
        // SAFETY: the standalone fixture observes one navigation edge.
        unsafe {
            fc_test_pad_menu_focus(keys.into())
        };
    }
    if out.shortcut {
        crate::log!("controller shortcut=start");
    }
    match out.maps {
        Some(Maps::Scan) => {
            host::scan();
            let maps = host::maps();
            with(|m| m.refreshed(maps));
        }
        Some(Maps::Select(index)) => host::select(index),
        None => (),
    }
    if let Some(chime) = out.sound {
        host::chime(match chime {
            Chime::Click => 154,
            Chime::Mode => 159,
        });
    }
    if let Some((id, p)) = out.highlight {
        crate::log!(
            "keyboard focus={} x={} y={} column={}",
            id,
            p.x,
            p.y,
            navigation::column(id)
        );
    }
    match out.pointer {
        Some(Pointer::Move(p)) => host::pointer(0x200, p),
        Some(Pointer::Hover(p)) if host::position() != p => host::pointer(0x200, p),
        Some(Pointer::Press(p)) => {
            host::pointer(0x200, p);
            host::pointer(0x201, p);
        }
        Some(Pointer::Release(p)) => host::pointer(0x202, p),
        Some(Pointer::Hold(down)) => host::hold(down),
        _ => (),
    }
    out.handled
}

pub(crate) fn key(scan: Scan, down: bool, modifiers: Modifiers) -> bool {
    let scene = scene();
    let held = host::held();
    apply(records(|r| {
        with(|m| m.key(r, scene, scan, down, modifiers, held))
    }))
}

pub(crate) fn setup(r: Records<'_>) -> bool {
    let scene = scene();
    with(|m| m.read(r, scene, Use::Input).is_some())
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "probe_menu_pointer"))]
pub(crate) unsafe extern "C" fn pointer(x: *mut i32, y: *mut i32, event: i32) -> i32 {
    // SAFETY: the screen provides two initialized, writable coordinates.
    let mut point = unsafe {
        Point {
            x: x.read(),
            y: y.read(),
        }
    };
    let scene = scene();
    let held = host::held();
    let out = records(|r| with(|m| m.pointer(r, scene, &mut point, event, held, monitor::now)));
    // SAFETY: both words remain live throughout this mouse event.
    unsafe {
        x.write(point.x);
        y.write(point.y);
    }
    apply(out).into()
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "probe_menu_wheel"))]
pub(crate) extern "C" fn wheel(amount: i32) -> i32 {
    let scene = scene();
    apply(records(|r| with(|m| m.wheel(r, scene, amount)))).into()
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_custom_focus"))]
pub(crate) extern "C" fn custom_focus() {
    let maps = host::maps();
    with(|m| m.custom_focus(maps));
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "probe_menu_blur"))]
pub(crate) extern "C" fn blur() {
    with(Menu::blur);
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_mainmenu_active() -> i32 {
    records(mainmenu::active).into()
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "probe_menu_take"))]
pub(crate) extern "C" fn take() -> i32 {
    let scene = scene();
    let ready = records(|r| with(|m| m.take_replays(r, scene)));
    if ready {
        crate::log!("replay library requested");
    }
    ready.into()
}

use crate::mainmenu::driver::{Driver, Pointer as ReplayPointer, Progress};

static DRIVER: State<Driver> = State::new(Driver::new());

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_drive_replay(now: Progress) -> i32 {
    let event = DRIVER
        .try_with(|driver| {
            driver.poll(now, |_| {
                let scene = scene();
                records(|r| with(|m| m.replay_target(r, scene, now.loaded != 0, now.finished != 0)))
            })
        })
        .expect("nested replay menu");
    let (pointer, point) = match event {
        Err(target) => return target as i32,
        Ok(None) => return 0,
        Ok(Some(event)) => event,
    };
    let message = match pointer {
        ReplayPointer::Move(attempt) => {
            let action = now.target().expect("replay move without target") as u8;
            crate::log!(
                "replay menu action={action} attempt={attempt} frame={} elapsed={}",
                now.frame,
                now.ms
            );
            0x200
        }
        ReplayPointer::Press => 0x201,
        ReplayPointer::Release => 0x202,
    };
    host::pointer(message, point);
    0
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_frontend_replay_target(
    loaded: i32,
    finished: i32,
    x: *mut i32,
    y: *mut i32,
) -> i32 {
    let scene = scene();
    if let Some(p) = records(|r| with(|m| m.replay_target(r, scene, loaded != 0, finished != 0))) {
        // SAFETY: the menu fixture lends two writable coordinate words.
        unsafe {
            x.write(p.x);
            y.write(p.y);
        }
        1
    } else {
        0
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_mainmenu_refresh_due(window: *mut c_void, elapsed: u32) -> i32 {
    // SAFETY: the application supplies its current live SDL window.
    let window = unsafe { monitor::Window::borrow(window) };
    let modal = modal();
    records(|r| with(|m| m.refresh_due(r, modal, elapsed, &window))).into()
}
