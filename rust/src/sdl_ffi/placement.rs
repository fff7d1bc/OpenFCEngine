//! Window-mode changes run on the SDL thread. A queued move may be
//! acknowledged only after the next shortcut has already arrived.
#[cfg(windows)]
use super::runtime::SDL_SetHintWithPriority;
use super::runtime::SDL_free;
use super::video::*;
#[cfg(feature = "module-tests")]
use crate::profile_ffi::Store;
use crate::{
    exclusive::State,
    profile::settings::Window,
    render::{
        output::Pixels,
        placement::{Area, requested},
    },
};
#[cfg(feature = "module-tests")]
use core::ffi::c_char;
use core::ffi::{CStr, c_void};

type Handle = *mut c_void;
const MINIMIZED: u64 = 0x40;
const MAXIMIZED: u64 = 0x80;

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_screen_fullscreen(enabled: i32);
    #[cfg(feature = "module-tests")]
    fn fc_test_profile_window(store: *const Store, rect: *mut Window, save: i32) -> i32;

    fn SDL_GetWindowPosition(window: Handle, x: *mut i32, y: *mut i32) -> bool;
    fn SDL_GetWindowBordersSize(
        window: Handle,
        top: *mut i32,
        left: *mut i32,
        bottom: *mut i32,
        right: *mut i32,
    ) -> bool;
    fn SDL_GetDisplayBounds(display: u32, rect: *mut Rect) -> bool;
    fn SDL_GetDisplayUsableBounds(display: u32, rect: *mut Rect) -> bool;
    fn SDL_SetWindowSize(window: Handle, width: i32, height: i32) -> bool;
    fn SDL_SetWindowPosition(window: Handle, x: i32, y: i32) -> bool;
    fn SDL_RestoreWindow(window: Handle) -> bool;
    fn SDL_SetWindowBordered(window: Handle, bordered: bool) -> bool;
    fn SDL_SetWindowResizable(window: Handle, resizable: bool) -> bool;
}

#[derive(Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub(crate) enum Mode {
    #[default]
    Windowed = 0,
    Fullscreen = 1,
    Borderless = 2,
}
impl Mode {
    // Wayland places top-level windows. A desktop-sized floating window
    // can straddle monitors. Ask the compositor to cover one output while
    // retaining the user's Borderless choice for preferences and F11.
    fn surface(self, wayland: bool) -> Self {
        if wayland && self == Self::Borderless {
            Self::Fullscreen
        } else {
            self
        }
    }

    pub(crate) fn from_id(id: i32) -> Self {
        match id {
            1 => Self::Fullscreen,
            2 => Self::Borderless,
            _ => Self::Windowed,
        }
    }
    pub(crate) fn name(self) -> &'static CStr {
        match self {
            Self::Windowed => c"WINDOWED",
            Self::Fullscreen => c"FULLSCREEN",
            Self::Borderless => c"BORDERLESS",
        }
    }
}

impl From<Rect> for Area {
    fn from(r: Rect) -> Self {
        Self {
            x: r.x,
            y: r.y,
            size: Pixels { w: r.w, h: r.h },
        }
    }
}

fn display_for(saved: Window) -> u32 {
    let (mut count, mut best, mut area) = (0, 0, 0);
    // SAFETY: SDL allocates the list of count IDs. We consume it on the
    // window thread and free it before any placement operation.
    unsafe {
        let ids = SDL_GetDisplays(&mut count);
        if ids.is_null() {
            return 0;
        }
        for i in 0..count {
            let display = *ids.add(i as usize);
            let mut r = Rect::default();
            if SDL_GetDisplayBounds(display, &mut r) {
                let shared = Area::from(r).overlap(saved);
                if shared > area {
                    area = shared;
                    best = display
                }
            }
        }
        SDL_free(ids.cast());
    }
    best
}

fn report(action: &str) {
    // SAFETY: read the thread's current error before any other SDL call.
    let text = unsafe { CStr::from_ptr(SDL_GetError()) };
    crate::log!("{action}: {}", text.to_string_lossy());
}

#[derive(Default, Clone, Copy)]
struct Desktop {
    window: Handle,
    wayland: bool,
    profile: bool,
    #[cfg(feature = "module-tests")]
    fixture: *const Store,
    normal: Option<Window>,
    mode: Mode,
    previous: Mode,
    height: i32,
    aspect: i32,
}
// SAFETY: snapshots contain only opaque handles. Only the SDL thread
// uses them between window initialization and close, including any
// synchronous notifications. Never hold the state gate over host calls.
unsafe impl Send for Desktop {}
static STATE: State<Option<Desktop>> = State::new(None);
fn update<R>(op: impl FnOnce(&mut Desktop) -> R) -> R {
    STATE
        .try_with(|d| op(d.get_or_insert_with(Desktop::default)))
        .expect("recursive placement update")
}
fn state() -> Desktop {
    update(|d| *d)
}

fn fullscreen(enabled: bool) {
    #[cfg(feature = "module-tests")]
    // SAFETY: the placement fixture supplies an isolated display transition.
    unsafe {
        fc_screen_fullscreen(enabled.into())
    }
    #[cfg(not(feature = "module-tests"))]
    super::screen::fullscreen(enabled);
}

impl Desktop {
    fn restore(&self) -> Option<Window> {
        if !self.profile {
            return None;
        }
        #[cfg(not(feature = "module-tests"))]
        {
            crate::frontend_ffi::window_record()
        }
        #[cfg(feature = "module-tests")]
        {
            let mut w = Window::default();
            (unsafe { fc_test_profile_window(self.fixture, &mut w, 0) } == 0).then_some(w)
        }
    }
    fn save(&self, rect: Window) -> bool {
        #[cfg(not(feature = "module-tests"))]
        {
            crate::frontend_ffi::save_window(rect)
        }
        #[cfg(feature = "module-tests")]
        {
            let mut copy = rect;
            unsafe { fc_test_profile_window(self.fixture, &mut copy, 1) == 0 }
        }
    }
    fn remember(&mut self) {
        if self.mode != Mode::Windowed {
            return;
        }
        let mut r = self.normal.unwrap_or_default();
        // SAFETY: all Desktop methods below run with a bound SDL window.
        // Settle a pending restore before sampling its manual rectangle.
        unsafe {
            if SDL_SyncWindow(self.window)
                && SDL_GetWindowFlags(self.window) & (MINIMIZED | MAXIMIZED) == 0
                && SDL_GetWindowPosition(self.window, &mut r.x, &mut r.y)
                && SDL_GetWindowSize(self.window, &mut r.width, &mut r.height)
                && r.width > 0
                && r.height > 0
            {
                self.normal = Some(r);
            }
        }
    }
    fn resize(&self, w: i32, h: i32) {
        if !unsafe { SDL_SetWindowSize(self.window, w, h) } {
            report("window size request failed")
        }
    }
    fn request(&self, x: i32, y: i32, w: i32, h: i32) -> bool {
        self.resize(w, h);
        let ok = unsafe { SDL_SetWindowPosition(self.window, x, y) };
        if !ok {
            report("window position left to desktop")
        }
        ok
    }
    fn client(&self, monitor: u32, request: Pixels) -> Pixels {
        let (mut points, mut output) = (Pixels::default(), Pixels::default());
        // SAFETY: copy the SDL-owned mode's density before querying the
        // window. Its current render target can be a temporary texture.
        unsafe {
            if monitor != SDL_GetDisplayForWindow(self.window)
                && SDL_GetWindowFlags(self.window) & SDL_WINDOW_HIGH_PIXEL_DENSITY != 0
                && let Some(mode) = SDL_GetDesktopDisplayMode(monitor).as_ref()
                && mode.density > 0.
            {
                return request.client(mode.density, points, output);
            }
            SDL_GetWindowSize(self.window, &mut points.w, &mut points.h);
            SDL_GetWindowSizeInPixels(self.window, &mut output.w, &mut output.h);
        }
        request.client(0., points, output)
    }
    fn placement(&self, monitor: u32, restore: bool) -> Option<Window> {
        let mut work = Rect::default();
        let (mut t, mut l, mut b, mut r) = (0, 0, 0, 0);
        // SAFETY: all outputs are writable for the duration of the query.
        unsafe {
            if !SDL_GetDisplayUsableBounds(monitor, &mut work)
                && !SDL_GetDisplayBounds(monitor, &mut work)
            {
                return None;
            }
            SDL_GetWindowBordersSize(self.window, &mut t, &mut l, &mut b, &mut r);
        }
        let area = Area::from(work).inset(t, l, b, r)?;
        let req = requested(self.height, self.aspect);
        let saved = self.normal.filter(|_| restore);
        let p = area.place(req, saved, || self.client(monitor, req));
        crate::log!(
            "window placement screen={monitor} requested={}x{} client={}x{} at={},{} work={}x{}",
            req.w,
            req.h,
            p.width,
            p.height,
            p.x,
            p.y,
            work.w,
            work.h
        );
        Some(p)
    }
    fn place(&mut self, mut monitor: u32, restore: bool, fullscreen: bool) -> u32 {
        let Some(mut p) = self.placement(monitor, restore) else {
            return monitor;
        };
        // Even when Wayland denies a top-level move, SDL uses the pending
        // position to choose the output for the next fullscreen request.
        let moved = self.request(p.x, p.y, p.width, p.height);
        let pending = moved || (fullscreen && self.wayland);
        if !pending {
            // A compositor can accept a resize but refuse the saved display.
            // Recompute from the original profile before remembering the
            // proposed size. Leave positioning to the desktop.
            let actual = unsafe { SDL_GetDisplayForWindow(self.window) };
            if actual != 0 && actual != monitor {
                monitor = actual;
                if let Some(local) = self.placement(actual, restore) {
                    p = local;
                    self.resize(p.width, p.height);
                }
            }
        } else if moved
            && fullscreen
            && unsafe {
                SDL_GetDisplayForWindow(self.window) != monitor && !SDL_SyncWindow(self.window)
            }
        {
            // Desktop fullscreen chooses its display from the current location.
            report("window move pending at fullscreen")
        }
        self.normal = Some(p);
        monitor
    }
    fn apply(&mut self, mut mode: Mode, mut monitor: u32, restore: bool, opening: bool) {
        let mut bounds = Rect::default();
        // SAFETY: the screen holds the window open through the full change.
        unsafe {
            if monitor == 0 {
                monitor = SDL_GetPrimaryDisplay()
            }
            if SDL_GetWindowFlags(self.window) & MAXIMIZED != 0 {
                SDL_RestoreWindow(self.window);
            }
            match self.mode.surface(self.wayland) {
                Mode::Fullscreen => fullscreen(false),
                Mode::Borderless => {
                    SDL_SetWindowBordered(self.window, true);
                    SDL_SetWindowResizable(self.window, true);
                }
                Mode::Windowed => {}
            }
        }
        let surface = mode.surface(self.wayland);
        if opening || surface != Mode::Borderless {
            monitor = self.place(monitor, restore, surface == Mode::Fullscreen);
        }
        // The saved display can differ from the one we could actually use.
        if surface == Mode::Borderless && !unsafe { SDL_GetDisplayBounds(monitor, &mut bounds) } {
            crate::log!("window missing display bounds, using fullscreen");
            mode = Mode::Fullscreen;
        }
        self.mode = mode;
        if mode != Mode::Windowed {
            self.previous = mode
        }
        update(|d| *d = *self);
        match mode.surface(self.wayland) {
            Mode::Borderless => {
                // Undecorated client without fullscreen's focus policy.
                unsafe {
                    SDL_SetWindowResizable(self.window, false);
                    SDL_SetWindowBordered(self.window, false);
                }
                self.request(bounds.x, bounds.y, bounds.w, bounds.h);
            }
            Mode::Fullscreen => fullscreen(true),
            Mode::Windowed => {}
        }
        crate::log!(
            "window mode={} screen={monitor}",
            mode.name().to_string_lossy()
        );
        update(|d| *d = *self);
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_window_name(mode: i32) -> *const c_char {
    Mode::from_id(mode).name().as_ptr()
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_window_mode() -> i32 {
    state().mode as i32
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_window_init(profile: *const Store, mode: i32, height: i32, aspect: i32) {
    initialize(!profile.is_null(), mode, height, aspect, profile)
}

pub(crate) fn initialize(
    profile: bool,
    mode: i32,
    height: i32,
    aspect: i32,
    #[cfg(feature = "module-tests")] fixture: *const Store,
) {
    let mode = Mode::from_id(mode);
    let mut d = Desktop {
        profile,
        #[cfg(feature = "module-tests")]
        fixture,
        window: super::window::current(),
        previous: Mode::Fullscreen,
        ..Default::default()
    };
    if d.window.is_null() {
        d.mode = mode;
        update(|s| *s = d);
        return;
    }
    // SAFETY: the screen owns the video subsystem through this query.
    let driver = unsafe { SDL_GetCurrentVideoDriver() };
    d.wayland = !driver.is_null() && unsafe { CStr::from_ptr(driver) } == c"wayland";
    #[cfg(windows)]
    // Preserve SDL overrides while requesting a popup without a taskbar.
    unsafe {
        SDL_SetHintWithPriority(c"SDL_BORDERLESS_WINDOWED_STYLE".as_ptr(), c"0".as_ptr(), 0);
    }
    d.height = height;
    d.aspect = if height == 0 { 0 } else { aspect };
    d.normal = d.restore();
    let monitor = d.normal.map_or(0, display_for);
    let restore = monitor != 0;
    let monitor = if restore {
        monitor
    } else {
        unsafe { SDL_GetDisplayForWindow(d.window) }
    };
    d.apply(mode, monitor, restore, true);
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_window_keep_for_original() {
    update(|d| {
        d.height = 0;
        d.aspect = 0;
        if let Some(saved) = &mut d.normal {
            let size = requested(0, 0);
            saved.requested_w = size.w;
            saved.requested_h = size.h;
        }
    })
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_window_set(mode: i32, height: i32, aspect: i32) {
    let mode = Mode::from_id(mode);
    let aspect = if height == 0 { 0 } else { aspect };
    let mut d = state();
    let changed = (height, aspect) != (d.height, d.aspect);
    d.height = height;
    d.aspect = aspect;
    if d.window.is_null() {
        d.mode = mode;
        update(|s| *s = d);
        return;
    }
    if mode == d.mode && !changed {
        return;
    }
    d.remember();
    let restore = !changed && d.normal.is_some();
    d.apply(
        mode,
        unsafe { SDL_GetDisplayForWindow(d.window) },
        restore,
        false,
    );
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_window_shortcut() {
    let d = state();
    let mode = if d.mode == Mode::Windowed {
        d.previous
    } else {
        Mode::Windowed
    };
    fc_window_set(mode as i32, d.height, d.aspect)
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_window_read_only() {
    update(|d| d.profile = false)
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_window_close() {
    let mut d = state();
    if !d.window.is_null() && d.profile {
        d.remember();
        if let Some(saved) = d.normal
            && !d.save(saved)
        {
            crate::log!("could not save window placement")
        }
    }
    update(|s| {
        s.window = core::ptr::null_mut();
        s.profile = false
    })
}
