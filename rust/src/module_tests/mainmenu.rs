//! The navigation probe owns a synthetic catalogue and keyboard. It
//! observes the live setup handler without a window or a running game.
use crate::{
    input::scan::{Modifiers, Scan},
    mainmenu::{
        Catalogue, Point,
        layout::{ACTIONS, MAP_FIRST, Use},
    },
    mainmenu_ffi::{self as ui, with},
    records::{Records, enter},
};
unsafe extern "C" {
    fn menu_custom_count() -> i32;
    fn menu_custom_active() -> i32;
    fn menu_custom_index() -> i32;
    fn menu_custom_scan();
    fn menu_custom_select(index: i32);
    fn menu_held() -> i32;
    fn menu_hold(down: i32);
    fn menu_position(x: *mut i32, y: *mut i32);
    fn menu_pointer(message: u32, x: i32, y: i32);
    fn menu_chime(id: u32);
}
// SAFETY: all callbacks below are synchronous fixture operations with
// primitive arguments. The only output pointers name local integers.
pub fn maps() -> Catalogue {
    unsafe {
        Catalogue {
            active: menu_custom_active() != 0,
            count: menu_custom_count().max(0) as usize,
            selected: usize::try_from(menu_custom_index()).ok(),
        }
    }
}
pub fn scan() {
    unsafe { menu_custom_scan() }
}
pub fn select(index: usize) {
    unsafe { menu_custom_select(index as i32) }
}
pub fn held() -> bool {
    unsafe { menu_held() != 0 }
}
pub fn hold(down: bool) {
    unsafe { menu_hold(down.into()) }
}
pub fn position() -> Point {
    let mut p = Point::default();
    unsafe { menu_position(&mut p.x, &mut p.y) };
    p
}
pub fn pointer(message: u32, p: Point) {
    unsafe { menu_pointer(message, p.x, p.y) }
}
pub fn chime(id: u32) {
    unsafe { menu_chime(id) }
}

#[unsafe(no_mangle)]
extern "C" fn probe_menu_key(scan: i32, down: i32, modifiers: u16) -> i32 {
    ui::key(Scan(scan as u32), down != 0, Modifiers(modifiers.into())).into()
}

fn records<T>(read: impl for<'a> FnOnce(Records<'a>) -> T) -> T {
    // SAFETY: the C caller installed the synthetic pages before invoking us.
    unsafe { enter(read) }
}

#[unsafe(no_mangle)]
extern "C" fn probe_menu_setup() -> i32 {
    records(ui::setup).into()
}

#[repr(C)]
struct State {
    focus: i32,
    displayed: i32,
    first: i32,
    until: u64,
    interval: u64,
    next: u64,
}

#[unsafe(no_mangle)]
extern "C" fn probe_menu_state() -> State {
    let id = |v: Option<usize>| v.map_or(-1, |i| i as i32);
    with(|m| State {
        focus: id(m.focus),
        displayed: id(m.displayed),
        first: m.first as i32,
        until: m.motion.until,
        interval: m.motion.interval,
        next: m.motion.next,
    })
}

#[unsafe(no_mangle)]
extern "C" fn probe_menu_focus(id: i32, display: i32) {
    let target = usize::try_from(id).ok().filter(|&key| key < ACTIONS);
    with(|m| {
        m.focus = target;
        if display != 0 {
            m.displayed = target;
        }
    });
}
#[unsafe(no_mangle)]
extern "C" fn probe_menu_pending(value: i32) {
    with(|m| m.replay_pending = value != 0)
}
#[unsafe(no_mangle)]
extern "C" fn probe_menu_labels(unavailable: i32) {
    with(|m| m.labels_unavailable = unavailable != 0)
}
#[unsafe(no_mangle)]
extern "C" fn probe_menu_paint(now: u64) {
    with(|m| {
        if let Some(sample) = m.motion.started(now, false) {
            crate::log!(
                "probe target={} actual={} longest={}",
                sample.target,
                sample.rate,
                sample.longest
            );
        }
    });
}

#[repr(C)]
#[derive(Default)]
struct Layout {
    valid: i32,
    campaign: i32,
    two: i32,
    sky: i32,
    map: i32,
    level: i32,
    maximum: i32,
    wrap: i32,
    enabled: u64,
}
#[unsafe(no_mangle)]
extern "C" fn probe_menu_layout(backdrop: i32) -> Layout {
    let purpose = if backdrop != 0 {
        Use::Backdrop
    } else {
        Use::Input
    };
    let scene = ui::scene();
    let Some(page) = records(|r| with(|m| m.read(r, scene, purpose))) else {
        return Layout::default();
    };
    Layout {
        valid: 1,
        campaign: page.campaign.into(),
        two: page.two.into(),
        sky: page.sky.into(),
        map: page.map as i32,
        level: page.level,
        maximum: page.maximum,
        wrap: page.wrap.into(),
        enabled: page
            .buttons
            .iter()
            .enumerate()
            .fold(0, |bits, (id, t)| bits | (u64::from(t.enabled) << id)),
    }
}

#[unsafe(no_mangle)]
extern "C" fn probe_menu_district(x: i32, y: i32, selected: i32) -> u32 {
    let scene = ui::scene();
    records(|r| {
        let Some(page) = with(|m| m.read(r, scene, Use::Input)) else {
            return 0;
        };
        let Some(art) = page.district(r, MAP_FIRST) else {
            return 0;
        };
        if selected < 0 {
            art.ink(r, x, y)
        } else {
            art.color(r, x, y, selected != 0)
        }
    })
}
#[unsafe(no_mangle)]
extern "C" fn probe_menu_caption(player: u32, row: u32) -> *const core::ffi::c_char {
    records(|r| {
        crate::mainmenu::layout::caption(r, player, row as usize)
            .map_or(core::ptr::null(), |s| s.as_ptr())
    })
}
unsafe extern "C" {
    fn menu_label(index: usize, text: *mut u8, name: *mut u32) -> i32;
    fn menu_status() -> *const core::ffi::c_char;
    fn menu_mask(index: usize, w: i32, h: i32, pixels: *mut u32) -> i32;
}
pub fn row(index: usize) -> Option<([u8; 260], [u32; 260])> {
    let mut text = [0; 260];
    let mut name = [0; 260];
    // SAFETY: the fixture fills two fixed-size captions synchronously.
    let ok = unsafe { menu_label(index, text.as_mut_ptr(), name.as_mut_ptr()) };
    (ok != 0).then_some((text, name))
}
pub fn status() -> Option<&'static core::ffi::CStr> {
    // SAFETY: the fixture supplies a static terminated message or NULL.
    unsafe {
        let message = menu_status();
        (!message.is_null()).then(|| core::ffi::CStr::from_ptr(message))
    }
}
pub fn mask(index: usize, w: i32, h: i32, pixels: &mut [u32]) -> bool {
    // SAFETY: the caller passes a packed software surface of exactly w*h.
    unsafe { menu_mask(index, w, h, pixels.as_mut_ptr()) != 0 }
}
