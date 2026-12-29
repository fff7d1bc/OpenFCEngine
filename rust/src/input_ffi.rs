//! Input roots on the game thread. The session can pump callbacks before
//! a keyboard sample. Never hold the desktop state through that operation.
use crate::{exclusive::State, input::desktop::Desktop, records::Records};

pub(crate) mod device;
mod edges;
pub(crate) mod focus;
pub(crate) mod pad;
pub(crate) mod session;
pub(crate) mod window;

static DESKTOP: State<Desktop> = State::new(Desktop::new());

#[cfg(not(feature = "module-tests"))]
pub(crate) fn position() -> (i32, i32) {
    with(|d| d.position())
}

pub(crate) fn with<T>(f: impl FnOnce(&mut Desktop) -> T) -> T {
    DESKTOP.try_with(f).expect("nested desktop input")
}

pub(crate) fn sample_players(r: Records<'_>) -> crate::input::session::Visit {
    // SAFETY: the live session owns the clock and any replay command.
    // It may change the key table or both clock records before returning.
    let visit = crate::lifecycle::sample().read(r);
    with(|d| d.sample(r));
    visit
}
pub(crate) fn shortcut() -> u32 {
    with(Desktop::shortcut)
}
pub(crate) fn clear_keys() {
    with(|d| {
        for key in 1..=255u8 {
            if d.bits(key) & 0x80 != 0 {
                d.set_held(key, false)
            }
        }
    })
}

pub(crate) fn reset_shortcuts() {
    with(Desktop::reset_shortcuts);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_desktop_begin(width: i32, height: i32) {
    with(|d| d.begin(width, height));
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_desktop_active() -> i32 {
    with(|d| d.active()).into()
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_post_close() {
    with(Desktop::close);
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_window_invalidate"))]
pub(crate) extern "C" fn invalidate() {
    with(Desktop::invalidate);
}

#[cfg(feature = "module-tests")]
#[repr(C)]
#[derive(Default)]
struct Message {
    kind: u32,
    x: i32,
    y: i32,
    button: u32,
    down: i32,
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_desktop_next() -> Message {
    use crate::input::desktop::Event;
    match with(Desktop::next) {
        None => Message::default(),
        Some(Event::Motion { x, y }) => Message {
            kind: 1,
            x,
            y,
            ..Message::default()
        },
        Some(Event::Button { x, y, button, down }) => Message {
            kind: 2,
            x,
            y,
            button,
            down: down.into(),
        },
        Some(Event::Redraw) => Message {
            kind: 3,
            ..Message::default()
        },
        Some(Event::Close) => Message {
            kind: 4,
            ..Message::default()
        },
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_key_bits(key: u32) -> u8 {
    with(|d| d.bits(key as u8))
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_set_held_key(key: u32, down: i32) {
    with(|d| d.set_held(key as u8, down != 0));
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_keyboard_event(key: u32, down: i32) {
    with(|d| d.key(key as u8, down != 0));
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_pointer_event(action: u32, x: i32, y: i32) {
    with(|d| d.pointer(action, x, y));
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_pointer_position(x: *mut i32, y: *mut i32) {
    let (left, top) = with(|d| d.position());
    // SAFETY: the caller supplies two writable integers, used only here.
    unsafe {
        x.write(left);
        y.write(top);
    }
}

#[cfg(not(feature = "module-tests"))]
pub(crate) use focus::closing;
#[cfg(feature = "module-tests")]
pub(crate) fn closing() -> bool {
    unsafe extern "C" {
        fn fc_window_close_requested() -> i32;
    }
    // SAFETY: modal fixtures provide their own close latch.
    unsafe { fc_window_close_requested() != 0 }
}
