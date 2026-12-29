//! Desktop review port. Only the presentation host owns video resources.
//! One pointer to a cached frame can be borrowed until the next decode.
use crate::{
    console, panel,
    replay::{
        Details, Point, Timeline,
        pause::{Choice, Comparison, Edits, Leave, Menu, Positions, Review, Screen, Step},
        review::History,
        transport::{Destination, Picture, Playback, Request, Speed},
    },
};
use core::ffi::c_void;
#[path = "viewer/cache.rs"]
mod cache;
#[path = "viewer/children.rs"]
mod children;
#[path = "viewer/local.rs"]
mod local;
#[path = "viewer/menu.rs"]
mod menu;
#[path = "viewer/playback.rs"]
mod playback;

#[cfg(feature = "module-tests")]
#[path = "viewer/module_tests.rs"]
mod module_tests;
#[path = "viewer/process.rs"]
mod process;
#[path = "viewer/session.rs"]
pub(crate) mod session;
use crate::render::history::{Frames, Picture as CachedPicture};
#[cfg(not(feature = "module-tests"))]
pub(crate) use process::launch;
#[cfg(not(feature = "module-tests"))]
pub(crate) use session::drift;

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
extern "C" fn fc_review_owner_check(_: *mut c_void) -> i32 {
    if session::owner_closed() { -1 } else { 0 }
}
use fc_review_owner_check as owner_check;

extern "C" fn review_time(position: u32) -> u64 {
    local::Index
        .seek(position as usize)
        .map_or(0, |p| p.elapsed)
}

#[cfg(not(feature = "module-tests"))]
use crate::render_ffi::presentation;
#[cfg(feature = "module-tests")]
mod presentation {
    // Standalone replay controls use a synthetic screen.
    pub fn appearance() -> i32 {
        unsafe { fc_appearance() }
    }
    unsafe extern "C" {
        fn fc_appearance() -> i32;
        fn fc_scene_active() -> i32;
        fn fc_scene_compare_ready(tick: u32) -> i32;
        fn fc_scene_can_switch() -> i32;
        fn fc_scene_texture() -> i32;
    }
    pub(super) fn active() -> bool {
        unsafe { fc_scene_active() != 0 }
    }
    pub(super) fn can_switch() -> bool {
        unsafe { fc_scene_can_switch() != 0 }
    }
    pub(super) fn compare_ready(tick: u32) -> bool {
        unsafe { fc_scene_compare_ready(tick) != 0 }
    }
    pub(super) fn texture() -> i32 {
        unsafe { fc_scene_texture() }
    }
}

struct Desktop<'a> {
    cache: Option<&'a Frames>,
}

impl Desktop<'_> {
    fn closing(&self) -> bool {
        session::closing() || session::owner_closed()
    }
    fn ready(&self, tick: u32) -> bool {
        presentation::compare_ready(tick)
    }
    fn pad(&self) -> bool {
        crate::input_ffi::pad::connected()
    }
    fn can_compare(&self) -> bool {
        presentation::active() || presentation::can_switch()
    }
    fn find(&self, tick: u32) -> Option<&CachedPicture> {
        self.cache?.find(tick)
    }
}
impl Screen for Desktop<'_> {
    fn closed(&self) -> bool {
        self.closing()
    }
    fn now(&self) -> u64 {
        crate::sdl_ffi::ticks()
    }
    fn bytes(&self) -> usize {
        self.cache.map_or(0, Frames::bytes)
    }
    fn menu(&mut self, menu: Menu<'_>) -> Choice {
        self.choose(menu)
    }
    fn note(&mut self, text: &mut [u8]) -> bool {
        panel::note(text, Some(owner_check))
    }
    fn compare(&mut self, at: Point, head: u32, armed: u32) -> Comparison {
        if at.tick != 0 && at.tick == head && self.ready(at.tick) {
            // SAFETY: the pause still owns the captured pair.
            let (look, texture) = (presentation::appearance(), presentation::texture());
            return match panel::compare_replay(look, texture, Some(owner_check)) {
                0 => Comparison::Stop,
                1.. => Comparison::Done,
                _ => Comparison::Unavailable,
            };
        }
        // Cached frames contain one renderer only. Never repeat a restart
        // after the armed input failed to produce a matching pair.
        if at.tick != 0 && (at.tick != head || at.tick != armed) && self.can_compare() {
            Comparison::Restart
        } else {
            Comparison::Unavailable
        }
    }
    fn inspect(&mut self, until: u64) -> Step {
        crate::pause_ffi::inspect(Some(owner_check), until)
    }
    fn previous(&self, tick: u32) -> Option<u32> {
        self.find(tick).map(|p| p.previous)
    }
    fn next(&self, tick: u32) -> Option<Point> {
        self.cache?.next(tick).map(CachedPicture::point)
    }
    fn show(&mut self, tick: u32) -> Option<Point> {
        let p = self.find(tick)?;
        // SAFETY: the renderer reads only, and the cache stays pinned.
        unsafe { cache::show(p) }.then(|| p.point())
    }
    fn log(&self, message: core::fmt::Arguments<'_>) {
        console::report(message);
    }
}

fn restart(request: &mut Request, from: u32, destination: Destination, speed: Speed) {
    request.restart(from, destination, speed);
    console::report(format_args!(
        "viewer rewind from={from} target={} inspect={} speed={}",
        request.back,
        request.inspect,
        speed.label().to_str().unwrap_or_default()
    ));
}

fn last(request: &mut Request) -> bool {
    let (p, fallback) = local::with(|s| {
        let p = s.read();
        (p, p.fallback(&s.history))
    });
    let Some(point) = fallback else {
        return false;
    };
    restart(
        request,
        p.head.tick,
        Destination {
            point,
            ..Destination::default()
        },
        p.speed,
    );
    true
}

fn drift_at(edits: &mut Edits, tick: u32) {
    if edits.first_difference(tick) {
        console::report(format_args!("viewer state differs tick={tick}"));
    }
}

fn review(
    p: &mut Playback,
    payload: &mut playback::Shared,
    cache: Option<&Frames>,
    head: u32,
    reached: bool,
) -> bool {
    let playback::Shared {
        request,
        details,
        edits,
    } = payload;
    console::report(format_args!(
        "viewer paused tick={head} target={}",
        i32::from(reached)
    ));
    let mut display = Desktop { cache };
    let mut review = Review {
        positions: &local::Index,
        details,
        edits,
        prior: request.prior != 0,
        playback: p,
    };
    match review.run(&mut display, head, reached) {
        Leave::Resume => false,
        Leave::Restart(destination) => {
            restart(request, head, destination, p.speed);
            true
        }
        Leave::Stop => true,
    }
}

// The isolated desktop driver presses and releases each control. It also
// asserts the raw action before the viewer applies it.
#[cfg(feature = "module-tests")]
mod fixture {
    use super::module_tests::Controls;
    use super::*;
    use crate::replay::{NOTE, review::Bookmarks};
    use core::ffi::{CStr, c_char};

    #[unsafe(no_mangle)]
    extern "C" fn fc_test_choose_rate(action: i32, rate: u32) -> u32 {
        menu::choose_rate(action, Speed::from_index(rate).unwrap_or_default()) as u32
    }

    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_test_review_menu(
        at: Point,
        head: u32,
        focus: i32,
        status: *const c_char,
        note: *const c_char,
        next_row: u32,
        back: u32,
        position: &mut u32,
        details: &Details,
        edits: &Edits,
        cache: *const c_void,
        state: &Controls,
        history: &History,
    ) -> i32 {
        // SAFETY: the isolated UI fixture supplies terminated status and note strings.
        let status = unsafe { CStr::from_ptr(status) };
        let mut bytes = [0u8; NOTE + 1];
        let note = if note.is_null() {
            None
        } else {
            let s = unsafe { CStr::from_ptr(note) }.to_bytes();
            bytes[..s.len()].copy_from_slice(s);
            Some(&bytes)
        };
        let m = Menu {
            at,
            head,
            focus,
            status,
            marks: Bookmarks { note, next_row },
            back,
            speed: state.read().speed,
            details,
            drift: edits.drift,
            edited: edits.count != 0,
            picture: at.tick != head || at.tick == history.latest(),
            armed_tick: state.armed,
            elapsed: state.elapsed,
        };
        // SAFETY: the caller holds its synthetic frame cache through the menu.
        let cache = unsafe { cache.cast::<Frames>().as_ref() };
        let (choice, idx) = Desktop { cache }.review(m);
        if choice == 9 {
            *position = idx as u32;
        }
        choice
    }
}
