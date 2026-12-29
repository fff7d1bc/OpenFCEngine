//! Window services run synchronously on the game thread. Release each
//! input borrow before calling a menu, starting a pump or changing focus.
use super::{device::physical, focus::closing, session, with};
#[cfg(feature = "module-tests")]
use crate::records::enter;
use crate::{
    exclusive::State,
    input::{
        desktop::{Desktop, Event},
        device::Event as Physical,
        opening::Opening,
        window::{self, Events, FOCUS, Splash},
    },
    mixer_ffi::watching,
    records::Records,
    sdl_ffi::{callbacks, events::Event as Raw, ticks, window as desktop},
};

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_screen_pump();
    fn fc_menu_motion(x: i32, y: i32);
    fn fc_menu_button(button: u32, down: i32);
    fn fc_redraw_window();
    fn fc_request_exit();
    #[cfg(feature = "module-tests")]
    fn fc_test_splash_disarm(mode: i32);
}

struct Host<'a>(Records<'a>);

impl Events for Host<'_> {
    fn session(&self) {
        // SAFETY: the live session owns recording and playback.
        crate::lifecycle::pump()
    }
    fn next(&self) -> Option<Event> {
        with(Desktop::next)
    }
    fn pump(&self) {
        // SAFETY: a pump may post more input. No queue borrow survives.
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_screen_pump()
        }
        #[cfg(not(feature = "module-tests"))]
        crate::sdl_ffi::screen::pump();
    }
    fn close(&self) {
        // SAFETY: report the close before dropping focus.
        crate::lifecycle::window_close()
    }
    fn motion(&self, x: i32, y: i32) {
        if cfg!(feature = "module-tests") {
            // SAFETY: window fixtures observe the original delivery order.
            unsafe { fc_menu_motion(x, y) }
        } else {
            crate::menu_ffi::motion(self.0, x, y);
        }
    }
    fn button(&self, button: u32, down: bool) {
        if cfg!(feature = "module-tests") {
            // SAFETY: the fixture may queue new input during this call.
            unsafe { fc_menu_button(button, down.into()) }
        } else {
            crate::menu_ffi::button(self.0, button, down);
        }
    }
    fn redraw(&self) {
        if cfg!(feature = "module-tests") {
            // SAFETY: the window fixture records this redraw.
            unsafe { fc_redraw_window() }
        } else {
            crate::startup_ffi::redraw(self.0);
        }
    }
    fn exit(&self) {
        if cfg!(feature = "module-tests") {
            // SAFETY: this fixture returns after recording the close.
            unsafe { fc_request_exit() }
        } else {
            crate::startup_ffi::request_exit(self.0);
        }
    }
}

pub(crate) fn process(r: Records<'_>) {
    window::process(r, &Host(r));
}

pub(crate) fn initialize(r: Records<'_>, width: u32, height: u32) {
    with(|d| d.begin(width as i32, height as i32));
    r.set_u8(FOCUS, 1);
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_main_window_init(width: u32, height: u32) {
    // SAFETY: the window fixture has allocated display records.
    unsafe { enter(|r| initialize(r, width, height)) }
}
pub(crate) fn poll(r: Records<'_>) -> bool {
    window::poll(r, &Host(r))
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_poll_quit() -> i32 {
    // SAFETY: called on the window thread while display records are live.
    unsafe { enter(|r| poll(r).into()) }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_process_events() {
    // SAFETY: as for polling. Exit is requested only after delivery.
    unsafe { enter(process) }
}
pub(crate) fn opening(r: Records<'_>, duration_ms: u32) {
    window::opening(r, &Host(r), duration_ms);
}

static OPENING: State<Opening> = State::new(Opening::idle());
fn image<T>(f: impl FnOnce(&mut Opening) -> T) -> T {
    OPENING.try_with(f).expect("nested opening input")
}
unsafe extern "C" fn opening_input(raw: *const Raw) -> i32 {
    // SAFETY: the pump borrows one live event for this call.
    let raw = unsafe { &*raw };
    if !desktop::owns(raw) {
        return 0;
    }
    let input = match physical(raw) {
        Some(Physical::Key {
            scan,
            modifiers,
            down,
            repeat,
        }) => Physical::Key {
            scan,
            modifiers,
            down,
            repeat: down && repeat,
        },
        Some(button @ Physical::Button { .. }) => button,
        _ => return 0,
    };
    let reply = image(|o| o.filter(input, closing()));
    if reply.detach {
        callbacks::opening(None);
    }
    reply.consume.into()
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
extern "C" fn fc_opening_begin() -> i32 {
    // Viewers acknowledge the first pump and retain their own filter.
    if watching() {
        return (!closing()).into();
    }
    if desktop::id() == 0 || session::current().playback || closing() {
        return 0;
    }
    callbacks::opening(Some(opening_input));
    image(Opening::begin);
    1
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
extern "C" fn fc_opening_pressed() -> i32 {
    ((watching() || image(|o| o.pressed())) && !closing()).into()
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
extern "C" fn fc_opening_end() {
    if watching() {
        return;
    }
    let (detach, pressed) = image(|o| (o.end(), o.pressed()));
    if detach {
        callbacks::opening(None);
    }
    if pressed {
        // Require neutral A/B/Start even when no movie follows the image.
        let mode = crate::input::controller::Mode::Off;
        #[cfg(not(feature = "module-tests"))]
        super::pad::pump(mode);
        #[cfg(feature = "module-tests")]
        // SAFETY: the opening fixture observes disarming without a device.
        unsafe {
            fc_test_splash_disarm(mode as i32)
        }
        crate::log!("opening image dismissed by input");
    }
}
impl Splash for Host<'_> {
    fn draw(&self) {
        crate::startup_ffi::splash(self.0);
    }
    fn ticks(&self) -> u64 {
        ticks()
    }
    fn begin(&self) -> bool {
        fc_opening_begin() != 0
    }
    fn pressed(&self) -> bool {
        fc_opening_pressed() != 0
    }
    fn wait(&self) {
        crate::clock_ffi::wait_frontend()
    }
    fn end(&self) {
        fc_opening_end()
    }
}
