//! Window-level presentation. SDL owns the window and the thread. The
//! renderer owns its two image slots. The session keeps only IDs and
//! copied counters while calling out to either one.
pub(crate) mod backend;
pub(crate) mod diagnostics;
pub(crate) mod driver;
pub(crate) mod frame;
pub(crate) mod pixels;
pub(crate) use pixels::{compare_frame, compare_start, pause_frame};
pub(crate) mod window;

use super::atlas;
use crate::{
    exclusive::State,
    profile::settings::MATERIALS,
    render::{
        decoder::Stats,
        mode::{self, Pixels},
        presentation::Timeline,
    },
    sdl_ffi::{ticks, video::*},
};
use backend::{Backend, Handle};
use core::{
    ffi::{CStr, c_char},
    ptr,
    sync::atomic::{AtomicBool, Ordering},
};

use crate::{
    actors::PLAYER_COUNT,
    mission::phase::{BOARD, PAUSE, PHASE, PLAY, SPLIT},
    records::{Records, enter},
};
const TEXTURE_MODES: i32 = 5;
type Paint = unsafe extern "C" fn(Handle, Handle, *const Rect, i32, i32) -> i32;

#[derive(Clone, Copy, Default)]
struct Session {
    output: Backend,
    window: Handle,
    owner: u64,
    screen: window::Screen,
    paint: Option<Paint>,
    gpu_program: Option<super::gpu::Program>,
    timeline: Timeline,
    allow_switch: bool,
    texture: i32,
    first_draw: u64,
    images: u32,
}
// SAFETY: handles are passive identifiers. The event watch only signals
// DIRTY. Renderer callbacks and handle access stay on the owner thread.
unsafe impl Send for Session {}

static SESSION: State<Option<Session>> = State::new(None);
static DIRTY: AtomicBool = AtomicBool::new(true);

fn update<T>(f: impl FnOnce(&mut Session) -> T) -> T {
    SESSION
        .try_with(|cell| f(cell.get_or_insert_with(Session::default)))
        .expect("recursive scene update")
}
fn state() -> Session {
    update(|s| *s)
}

pub(crate) use crate::frontend_ffi::appearance;
pub(crate) fn phase() -> u32 {
    // SAFETY: presentation runs synchronously on the engine thread.
    unsafe { enter(|r| r.u32(PHASE)) }
}
pub(crate) fn window() -> Handle {
    crate::sdl_ffi::window::current()
}

pub(super) fn error() -> alloc::string::String {
    unsafe { text(SDL_GetError()) }
}

/// The caller supplies null or a readable, terminated diagnostic string.
unsafe fn text(name: *const c_char) -> alloc::string::String {
    if name.is_null() {
        return alloc::string::String::new();
    }
    // SAFETY: copy now, never keep a reference to a renderer name or
    // diagnostic past the call that borrowed it.
    unsafe { CStr::from_ptr(name) }
        .to_string_lossy()
        .into_owned()
}

pub(crate) fn active() -> bool {
    update(|s| s.timeline.active(s.output.attached()))
}
pub(crate) fn texture() -> i32 {
    update(|s| s.texture)
}
pub(crate) fn capturing() -> bool {
    update(|s| s.timeline.capturing(s.output.attached()))
}
pub(crate) fn compare_ready(tick: u32) -> bool {
    update(|s| s.timeline.compare_ready(!s.output.decoded.is_null(), tick))
}
pub(crate) fn arm(enable: bool) {
    update(|s| s.timeline.comparison.arm(enable && s.output.attached()))
}
pub(crate) fn wide() -> i32 {
    let margin = update(|s| s.timeline.margin(s.output.attached()));
    // SAFETY: the display can request a margin between draws, e.g.
    // during pause. Take a fresh snapshot after releasing the session.
    Timeline::camera_margin(margin, || unsafe { enter(cameras) })
}
fn cameras(r: Records<'_>) -> u32 {
    crate::render::presentation::camera_count(r.u32(PHASE), r.u8(SPLIT) != 0, r.u32(PLAYER_COUNT))
}
pub(crate) fn can_switch() -> bool {
    let s = state();
    s.allow_switch && s.output.attached() && s.owner == backend::thread() && s.window == window()
}
pub(crate) fn set_texture(mode: i32) {
    if (0..TEXTURE_MODES).contains(&mode) && texture() != mode {
        update(|s| s.texture = mode);
        crate::log!("texture session mode={mode}");
    }
}

pub(crate) fn map(enabled: bool) {
    update(|s| s.timeline.map = enabled)
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_scene_active() -> i32 {
    active().into()
}
pub(crate) fn compare_pending() -> bool {
    update(|s| s.timeline.comparison.pending)
}
pub(crate) fn fc_scene_viewer_step(tick: u32, omit: i32) {
    update(|s| s.timeline.step(tick, omit != 0))
}
pub(crate) fn play_ready(tick: u32) -> bool {
    update(|s| s.timeline.play_ready(s.output.attached(), tick))
}

pub(crate) unsafe fn request(height: i32, aspect: i32, probe: i32, logs: *const c_char) {
    // SAFETY: the caller passes a stable, terminated log path or null.
    let (height, aspect) = unsafe { diagnostics::configure(height, aspect, probe != 0, logs) };
    let target = mode::target(height, aspect);
    // SAFETY: SDL copies the selected hint synchronously. An HD-capable
    // renderer can still be useful for comparisons in Original.
    let allow = unsafe { SDL_GetHintBoolean(c"FC_LIVE_DISPLAY".as_ptr(), true) };
    update(|s| s.allow_switch = allow);
    if target.h == 0 && !allow {
        return;
    }
    driver::request();
    update(|s| s.timeline.set_target(target, aspect));
    crate::log!("scene request={}x{} aspect={aspect}", target.w, target.h);
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_scene_open(binary: *const c_char) {
    atlas::enable(false);
    let paint = driver::watch(true, Some(window::overlay));
    let owner = backend::thread();
    let window = window();
    let mut s = state();
    if !s.output.attached() && (s.timeline.target.h != 0 || s.allow_switch) {
        let Pixels { w, h } = s.timeline.target;
        if let Some(output) = unsafe { super::gl::open(window, w, h, !binary.is_null()) } {
            s.output = output;
        }
    }
    update(|live| {
        live.paint = paint;
        live.window = window;
        live.owner = owner;
        live.output = s.output;
    });
    window::measure(window);
    if !s.output.attached() {
        return;
    }
    atlas::enable(true);
    if !binary.is_null() {
        // SAFETY: the terminated executable identity is valid throughout open.
        super::texture::begin(Some(unsafe { CStr::from_ptr(binary) }.to_bytes()));
    }
}

fn release() {
    arm(false);
    let output = state().output;
    if let Some(close) = output.close.filter(|_| output.attached()) {
        // SAFETY: no Current guard survives a release.
        unsafe { close(output.state) }
    }
    update(|s| {
        s.output = Backend::default();
        s.timeline.release()
    });
    atlas::enable(false);
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_scene_close() {
    let s = state();
    driver::watch(false, s.paint);
    super::texture::begin(None);
    if s.output.attached() {
        let c = s.timeline.counts;
        crate::log!(
            "scene totals submitted={} shown={} skipped={} images={}",
            c.submitted,
            c.shown,
            c.skipped,
            s.images
        );
        release();
    }
    update(|s| *s = Session::default());
    diagnostics::clear();
    DIRTY.store(true, Ordering::Relaxed);
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_scene_clear() {
    update(|s| s.timeline.discard());
    let s = state();
    if let Some(_current) = s.output.enter(s.owner) {
        // SAFETY: reset borrows the active renderer synchronously.
        unsafe { s.output.reset.expect("reset")(s.output.state) }
    }
}

pub(crate) fn change(height: i32, aspect: i32) -> i32 {
    if !mode::valid(height, aspect) || !can_switch() || state().timeline.first.is_some() {
        return 0;
    }
    let phase = phase();
    if matches!(phase, PLAY | PAUSE) {
        return 0;
    }
    let s = state();
    let target = mode::target(height, aspect);
    let Some(current) = s.output.enter(s.owner) else {
        return 0;
    };
    // SAFETY: no camera is pending and no pause image can be borrowed.
    unsafe {
        s.output.reset.expect("reset")(s.output.state);
        if target != s.timeline.target {
            s.output.drop_targets.expect("drop targets")(s.output.state)
        }
    }
    drop(current);
    update(|s| {
        s.timeline.discard();
        s.timeline.set_target(target, aspect)
    });
    atlas::enable(true);
    DIRTY.store(true, Ordering::Relaxed);
    let size = if target.h == 0 {
        mode::ORIGINAL
    } else {
        target
    };
    crate::log!(
        "scene changed window={} phase={phase} height={height} aspect={aspect} active={} render={}x{}",
        window::id(s.window),
        active() as i32,
        size.w,
        size.h
    );
    1
}

pub(crate) fn setup(active: bool) -> bool {
    let output = state().output;
    // SAFETY: only the screen owner negotiates setup mode for the active renderer.
    output
        .setup
        .is_some_and(|setup| unsafe { setup(output.state, active) })
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_scene_prepare_textures() {
    let s = state();
    if !s.timeline.active(s.output.attached()) {
        return;
    }
    let Some(current) = s.output.enter(s.owner) else {
        return;
    };
    let start = ticks();
    // SAFETY: backend calls use the live context and do not retain the
    // borrowed page table. Menu traffic cannot change the level during warmup.
    let warm = s
        .output
        .warm
        .map_or(0, |f| unsafe { f(s.output.state, s.texture, appearance()) });
    let details = appearance() & MATERIALS;
    if details != 0 {
        crate::log!("HD details={details} mode={}", s.texture)
    }
    if warm != 0 {
        crate::log!(
            "scene prepare blends={warm} ms={}",
            ticks().wrapping_sub(start) as u32
        )
    }
    if s.texture == 0 {
        return;
    }
    let start = ticks();
    let pages = atlas::pages();
    let loaded = pages.iter().filter(|p| p.serial != 0).count();
    let mut stats = Stats::default();
    unsafe {
        s.output.prepare.expect("prepare")(s.output.state, s.texture, pages.as_ptr(), &mut stats)
    }
    drop(current);
    update(|s| s.timeline.visit.uploaded(&stats));
    crate::log!(
        "texture ready mode={} sheets={loaded} uploads={} bytes={} failures={} ms={}",
        s.texture,
        stats.art_uploads,
        stats.art_bytes,
        stats.art_failures,
        ticks().wrapping_sub(start) as u32
    );
}
