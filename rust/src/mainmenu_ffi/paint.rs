//! One resize may replace the font, marker and wide filename textures.
//! Keep only those SDL resources between draws. Always sample button
//! records again, including while a modal owns the input.
use super::{host, modal, records, with};
use crate::{
    exclusive::State,
    mainmenu::{
        CARD, GOLD, Point, district,
        layout::{self, *},
        letters,
    },
    records::Records,
    sdl_ffi::{
        self,
        canvas::{Canvas, Filter, Texture},
        monitor,
        runtime::SDL_getenv,
        video::{FRect, Rect as Frame},
    },
    stdio::Text,
};
use core::{
    ffi::{CStr, c_char, c_void},
    fmt::Write,
    sync::atomic::{AtomicBool, Ordering::Relaxed},
};
mod draw;
mod page;

const WHITE: u32 = 0xd6e8ff;
const BLUE: u32 = 0x70bfff;
const MUTED: u32 = 0x6a7894;
const DARK: u32 = 0x01031b;
const AMBER: u32 = 0xffedc4;

struct Row {
    name: [u32; 260],
    w: i32,
    h: i32,
    texture: Option<Texture>,
}

impl Row {
    const fn new() -> Self {
        Self {
            name: [0; 260],
            w: 0,
            h: 0,
            texture: None,
        }
    }
}

struct Images {
    renderer: usize,
    font: Option<Texture>,
    cell: i32,
    marker: Option<Texture>,
    key: (u32, u32, bool),
    rows: [Row; PAGE],
}

impl Images {
    const fn new() -> Self {
        Self {
            renderer: 0,
            font: None,
            cell: 0,
            marker: None,
            key: (0, 0, false),
            rows: [const { Row::new() }; PAGE],
        }
    }
    fn clear(&mut self, canvas: &Canvas) {
        canvas.discard(&mut self.font);
        canvas.discard(&mut self.marker);
        for row in &mut self.rows {
            canvas.discard(&mut row.texture);
        }
        *self = Self::new();
    }
}

struct Shots {
    path: [u8; 2048],
    length: usize,
    serial: u32,
    prior: i32,
    last: u32,
}
impl Shots {
    const fn new() -> Self {
        Self {
            path: [0; 2048],
            length: 0,
            serial: 0,
            prior: -2,
            last: 0,
        }
    }
    fn directory(&mut self, path: &CStr) {
        let dir = path.to_bytes();
        if dir.is_empty() || dir.len() + 14 > self.path.len() {
            return;
        }
        self.length = dir.len();
        self.path[..dir.len()].copy_from_slice(dir);
    }
    fn save(&mut self, screen: &Screen<'_>, layout: &Layout) {
        let now = sdl_ffi::ticks() as u32;
        let focus = screen.focus.map_or(-1, |id| id as i32);
        if self.length == 0
            || self.serial >= 40
            || (focus == self.prior && now.wrapping_sub(self.last) < 650)
        {
            return;
        }
        self.prior = focus;
        self.last = now;
        let serial = self.serial;
        self.serial += 1;
        let suffix = &mut self.path[self.length..];
        if write!(Text(suffix), "/menu-{serial:03}.bmp").is_err() {
            return;
        }
        let Ok(path) = CStr::from_bytes_until_nul(&self.path) else {
            return;
        };
        if screen.canvas.capture(path) {
            crate::log!(
                "menu shot={serial:03} size={}x{} focus={focus} campaign={} map={} level={} available={} two={}",
                screen.width,
                screen.height,
                u8::from(layout.campaign),
                layout.map,
                layout.level,
                layout.maximum,
                u8::from(layout.two)
            );
        }
    }
}

struct Video {
    images: Images,
    fitted: bool,
    shots: Shots,
}
static VIDEO: State<Video> = State::new(Video {
    images: Images::new(),
    fitted: false,
    shots: Shots::new(),
});
static REPORTED: AtomicBool = AtomicBool::new(false);

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_mainmenu_init(logs: *const c_char) {
    let mut shots = Shots::new();
    if !logs.is_null() {
        // SAFETY: the registration caller and SDL supply terminated paths.
        // Copy the chosen directory before either pointer may expire.
        unsafe {
            let enabled = SDL_getenv(c"OPENFC_MENU_SHOTS".as_ptr());
            if !enabled.is_null() && CStr::from_ptr(enabled) == c"1" {
                shots.directory(CStr::from_ptr(logs));
            }
        }
    }
    VIDEO.try_with(|video| video.shots = shots);
    #[cfg(not(feature = "module-tests"))]
    crate::sdl_ffi::callbacks::setup(paint);
    #[cfg(feature = "module-tests")]
    crate::sdl_ffi::callbacks::setup(paint, super::pointer, super::wheel, retire);
}

pub(crate) unsafe extern "C" fn retire(renderer: *mut c_void) {
    // SAFETY: the screen calls us immediately before destruction.
    if let Some(canvas) = unsafe { Canvas::borrow(renderer, core::ptr::null_mut()) } {
        VIDEO
            .try_with(|v| {
                v.images.clear(&canvas);
                v.fitted = false;
                v.shots = Shots::new();
            })
            .expect("retiring renderer during menu paint");
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_mainmenu_modal(
    renderer: *mut c_void,
    base: *mut c_void,
    fit: *const Frame,
    w: i32,
    h: i32,
) -> i32 {
    if !modal() {
        return 0;
    }
    // SAFETY: the active panel and setup draw synchronously into this
    // same renderer. No menu state remains borrowed when the panel draws.
    let extended = unsafe { paint(renderer, base, fit, w, h) };
    unsafe { crate::panel_ffi::draw::paint(renderer, fit, if extended != 0 { w } else { 0 }) };
    1
}

struct Screen<'a> {
    canvas: &'a Canvas,
    fit: Frame,
    width: i32,
    height: i32,
    focus: Option<usize>,
    first: usize,
}

unsafe extern "C" fn paint(
    renderer: *mut c_void,
    base: *mut c_void,
    fit: *const Frame,
    w: i32,
    h: i32,
) -> i32 {
    let scene = super::scene();
    let backdrop = scene.modal;
    if !backdrop && with(|menu| menu.motion.interval != 0) {
        let now = monitor::now();
        if let Some(sample) = with(|menu| menu.motion.started(now, REPORTED.load(Relaxed))) {
            crate::log!(
                "setup pointer target={:.2} Hz paints={:.2}/s longest={:.2} ms",
                sample.target,
                sample.rate,
                sample.longest
            );
            REPORTED.store(true, Relaxed);
        }
    }
    // SAFETY: the screen lends its renderer, optional base and fitted
    // rectangle for this call. Copy the rectangle before drawing.
    let Some(canvas) = (unsafe { Canvas::borrow(renderer, base) }) else {
        return 0;
    };
    let Some(fit) = (unsafe { fit.as_ref().copied() }) else {
        return 0;
    };
    records(|r| {
        // A loading card can appear before the menu flag is cleared.
        // Keep the first legal screen's bright letters out of the bars.
        if r.u32(CARD) != 0 {
            if !backdrop
                && VIDEO.try_with(|video| !video.fitted) == Some(true)
                && (fit.w < w || fit.h < h)
            {
                draw::borders(&canvas, fit, w, h);
            }
            return 0;
        }
        let purpose = if backdrop { Use::Backdrop } else { Use::Input };
        let (layout, focus, first) =
            with(|menu| (menu.read(r, scene, purpose), menu.focus, menu.first));
        let Some(layout) = layout else { return 0 };
        if !crate::mainmenu::fits(fit.w, fit.h) || base.is_null() {
            return 0;
        }
        let screen = Screen {
            canvas: &canvas,
            fit,
            width: w,
            height: h,
            focus,
            first,
        };
        let updated = VIDEO
            .try_with(|video| {
                video.fitted = true;
                let old = canvas.color();
                let updated = screen.paint(r, &layout, &mut video.images, backdrop, scene.maps);
                canvas.set_color(old);
                if !backdrop {
                    video.shots.save(&screen, &layout);
                }
                updated
            })
            .unwrap_or(false);
        if !backdrop {
            with(|menu| {
                menu.displayed = focus;
                menu.labels_unavailable = !updated;
            });
        }
        (!backdrop || updated).into()
    })
}
