//! A modal owns the desktop thread until it returns. Paint and scripted
//! input may re-enter through the presenter. They see the current cursor
//! and a fresh snapshot of the caller's captions on each visit.
use crate::{
    dialogs::{
        self, Dialog, Page,
        navigation::{Action, Adjustment, Cursor},
        note::Draft,
    },
    input::controller::Mode,
    panel::{self, BACK, Check, MAX_ROWS, Panel, Values},
    pause_ffi,
    sdl_ffi::{self, events::Event, window},
};
use core::{
    cell::{Cell, RefCell},
    ffi::{c_char, c_void},
    ptr,
    sync::atomic::{AtomicPtr, Ordering},
};
mod comparison;
pub(crate) mod draw;
mod host;
pub(crate) use host::fc_panel_start;
mod input;
#[cfg(feature = "module-tests")]
#[path = "module_tests/panel.rs"]
mod probe;
#[cfg(feature = "module-tests")]
#[path = "module_tests/panel_input.rs"]
mod raw;
mod screenshots;
pub use comparison::compare_replay;
#[cfg(not(feature = "module-tests"))]
pub(crate) use draw::ribbon;

type Label = *const c_char;
type Handle = *mut c_void;
/// A panel with changing content or a text field.
/// The loop polls at the panel's requested interval. A negative result
/// interrupts the page without activating a row. A positive one asks for a repaint.
pub(crate) trait Updating {
    /// Polling may be more frequent than painting. Only changed views redraw.
    fn refresh_ms(&self) -> u32 {
        50
    }
    fn refresh(&mut self) -> i32 {
        0
    }
    fn resize(&mut self) {}
    /// A replacement offer must not inherit a press on the old Confirm row.
    fn reset_press_on_refresh(&self) -> bool {
        false
    }
    fn typing(&self) -> bool {
        false
    }
    /// Consume a text or key event and return focus to the first action.
    fn edit(&mut self, _event: &Event) -> bool {
        false
    }
    fn view(&self) -> Dialog<'_>;
}
enum Source<'a> {
    Updating(RefCell<&'a mut dyn Updating>, i32),
    Native(&'a Dialog<'a>, i32, Adjustment),
    #[cfg(feature = "module-tests")]
    Legacy(raw::Legacy),
    Editor,
}
impl Source<'_> {
    fn typing(&self) -> bool {
        match self {
            Self::Editor => true,
            Self::Updating(source, _) => source.borrow().typing(),
            _ => false,
        }
    }

    fn initial(&self) -> Option<(Cursor, input::Controller)> {
        let initialize = |d: &Dialog<'_>, focus, changes| {
            Some((Cursor::begin(d, focus, changes)?, input::Controller::new(d)))
        };
        match self {
            Self::Updating(source, focus) => {
                initialize(&source.borrow().view(), *focus, Adjustment::IDLE)
            }
            Self::Native(d, focus, changes) => initialize(d, *focus, *changes),
            #[cfg(feature = "module-tests")]
            Self::Legacy(old) => {
                let (d, focus, changes) = old.snapshot()?;
                initialize(&d, focus, changes)
            }
            Self::Editor => Draft::new(1).visit(|d| initialize(d, 1, Adjustment::IDLE)),
        }
    }
}

struct Live<'a> {
    source: Source<'a>,
    cursor: Cell<Cursor>,
    editor: Cell<Draft>,
    painted: Cell<bool>,
    capture: Cell<bool>,
}
struct Outcome {
    answer: i32,
    interrupted: bool,
    cursor: Option<Cursor>,
    editor: Option<Draft>,
}
impl Outcome {
    const BACK: Self = Self {
        answer: BACK,
        interrupted: true,
        cursor: None,
        editor: None,
    };
}

static ACTIVE: AtomicPtr<c_void> = AtomicPtr::new(ptr::null_mut());
pub(crate) fn active() -> bool {
    !ACTIVE.load(Ordering::Acquire).is_null()
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_panel_active")]
extern "C" fn fc_panel_active() -> i32 {
    active().into()
}

/// The presenter calls synchronously on the same thread. No callback
/// can replace the active pointer until this entire visit has unwound.
struct Guard<'a, 'source>(&'a Live<'source>);
impl Drop for Guard<'_, '_> {
    fn drop(&mut self) {
        ACTIVE.store(ptr::null_mut(), Ordering::Release);
    }
}
fn install<'a, 'source>(live: &'a Live<'source>) -> Option<Guard<'a, 'source>> {
    ACTIVE
        .compare_exchange(
            ptr::null_mut(),
            ptr::from_ref(live).cast_mut().cast(),
            Ordering::AcqRel,
            Ordering::Acquire,
        )
        .ok()?;
    Some(Guard(live))
}
unsafe fn current<T>(f: impl FnOnce(&Live<'_>) -> T) -> Option<T> {
    let p = ACTIVE.load(Ordering::Acquire).cast::<Live<'_>>();
    // SAFETY: the SDL callback is synchronous with the install guard
    // above. Only the active flag can be read from another thread.
    unsafe { p.as_ref() }.map(f)
}

impl Live<'_> {
    fn view<T>(&self, f: impl FnOnce(&Dialog<'_>) -> T) -> Option<T> {
        match &self.source {
            // Refresh may ask the host to redraw. That nested visit must
            // wait for the next complete device sample.
            Source::Updating(source, _) => Some(f(&source.try_borrow().ok()?.view())),
            Source::Native(d, ..) => Some(f(d)),
            #[cfg(feature = "module-tests")]
            Source::Legacy(old) => old.snapshot().map(|(d, ..)| f(&d)),
            Source::Editor => Some(self.editor.get().visit(f)),
        }
    }
    fn publish(&self, cursor: Cursor) {
        self.cursor.set(cursor);
        #[cfg(feature = "module-tests")]
        if let Source::Legacy(old) = &self.source {
            old.publish(cursor.focus, cursor.changes)
        }
    }
    fn repaint(&self, window: Handle, seen: bool) -> bool {
        let mut c = self.cursor.get();
        if !self.painted.get() || c.dirty || !seen {
            self.view(|d| {
                if matches!(d.page, Page::Guide) && c.focus < d.rows - 1 {
                    if !seen || c.topic != c.focus {
                        crate::log!("guide topic={} {}", c.focus, label(d.label(c.focus)));
                    }
                    c.topic = c.focus
                }
            });
            c.dirty = false;
            self.cursor.set(c);
            self.capture.set(host::capture() && !self.source.typing());
            if !pause_ffi::draw_pause(window, Some(draw::overlay)) {
                self.painted.set(false);
                host::present()
            }
            self.capture.set(false);
        }
        self.painted.get()
    }
    fn run(
        &self,
        check: Check,
        context: Handle,
        mut capture: Option<&mut host::Capture>,
        mut pad: input::Controller,
        window: Handle,
    ) -> Action {
        let mode = pad.mode(capture.is_some());
        let refresh_ms = match &self.source {
            Source::Updating(source, _) => source.borrow().refresh_ms(),
            _ => 50,
        };
        let wait_ms = refresh_ms.min(12) as i32;
        let mut refreshed = sdl_ffi::ticks() as u32;
        let mut connected = host::connected();
        let mut seen = false;
        loop {
            if (check.is_some() || matches!(self.source, Source::Updating(..)))
                && (sdl_ffi::ticks() as u32).wrapping_sub(refreshed) >= refresh_ms
            {
                refreshed = sdl_ffi::ticks() as u32;
                let state = match &self.source {
                    Source::Updating(source, _) => source.borrow_mut().refresh(),
                    _ => check.unwrap()(context),
                };
                if state < 0 {
                    return Action::Stop;
                }
                self.view(|d| pad.refresh(d));
                if state != 0 {
                    if let Source::Updating(source, _) = &self.source
                        && source.borrow().reset_press_on_refresh()
                    {
                        let mut cursor = self.cursor.get();
                        self.view(|d| cursor.blur(d));
                        self.publish(cursor);
                    }
                    self.painted.set(false)
                }
            }
            if !self.repaint(window, seen) {
                crate::log!("panel unavailable");
                return Action::Stop;
            }
            seen = true;
            host::pump(mode);
            if !pad.controls {
                let present = host::connected();
                if present != connected {
                    connected = present;
                    self.painted.set(false)
                }
                if !present {
                    host::disconnect()
                }
            }
            if !host::drive() {
                return Action::Stop;
            }
            let Some(e) = Event::wait(wait_ms) else {
                continue;
            };
            host::update_hints(&e);
            let action = self.event(window, &e, context, capture.as_deref_mut(), &mut pad);
            match action {
                Action::Stay => {}
                Action::Click => click(),
                _ => return action,
            }
        }
    }
}
fn label(text: &[u8]) -> &str {
    core::str::from_utf8(text).unwrap_or_default()
}
fn show_dialog(
    source: Source<'_>,
    check: Check,
    context: Handle,
    capture: Option<&mut host::Capture>,
) -> Outcome {
    visit(source, check, context, capture, 0)
}
fn visit(
    source: Source<'_>,
    check: Check,
    context: Handle,
    capture: Option<&mut host::Capture>,
    capacity: usize,
) -> Outcome {
    let Some((cursor, pad)) = source.initial() else {
        return Outcome::BACK;
    };
    if pad.testing {
        host::pump(Mode::Off)
    }
    let window = window::current();
    if host::closing() || window.is_null() || active() || pause_ffi::inspecting() {
        return Outcome::BACK;
    }
    let _typing = if source.typing() {
        let Some(typing) = host::Typing::enter(window) else {
            return Outcome::BACK;
        };
        Some(typing)
    } else {
        None
    };
    host::clear_keys();
    let live = Live {
        source,
        cursor: Cell::new(cursor),
        editor: Cell::new(Draft::new(capacity)),
        painted: Cell::new(false),
        capture: Cell::new(false),
    };
    let Some(guard) = install(&live) else {
        return Outcome::BACK;
    };
    live.publish(cursor);
    let pointer = host::Pointer::save();
    host::cursor(true);
    live.view(|d| crate::log!("panel open {} focus={}", label(d.title), cursor.focus));
    let result = guard.0.run(check, context, capture, pad, window);
    let answer = result.exit().unwrap_or(BACK);
    if live.view(|d| result.audible(d)) == Some(true) {
        click()
    }
    host::pump(Mode::Off);
    drop(guard);
    drop(pointer);
    live.view(|d| crate::log!("panel close {} action={}", label(d.title), answer));
    Outcome {
        answer,
        interrupted: matches!(result, Action::Stop),
        cursor: Some(live.cursor.get()),
        editor: matches!(live.source, Source::Editor).then(|| live.editor.get()),
    }
}

pub fn show(p: &mut Panel<'_>) -> i32 {
    if p.rows > MAX_ROWS || p.focus as usize >= p.rows {
        return BACK;
    }
    let d = Dialog::from_panel(p);
    let out = show_dialog(
        Source::Native(&d, p.focus, Adjustment::IDLE),
        None,
        ptr::null_mut(),
        None,
    );
    if let Some(cursor) = out.cursor {
        p.focus = cursor.focus
    }
    out.answer
}
pub fn settings(p: &mut Panel<'_>, values: &mut Values<'_>, check: Check) -> i32 {
    if p.rows > MAX_ROWS || p.focus as usize >= p.rows {
        return BACK;
    }
    let mut d = Dialog::from_panel(p);
    let initial = d.with_values(values);
    let out = show_dialog(
        Source::Native(&d, p.focus, initial),
        check,
        ptr::null_mut(),
        None,
    );
    if let Some(cursor) = out.cursor {
        p.focus = cursor.focus;
        if let panel::Page::Replay(panel::Replay::Review { track, .. }) = &mut values.page {
            track.position = cursor.changes.preview;
            track.keyboard = cursor.changes.keyboard
        }
    }
    out.answer
}

pub fn note(text: &mut [u8], check: Check) -> bool {
    if text.is_empty() {
        return false;
    }
    text[0] = 0;
    if text.len() < 2 {
        return false;
    }
    let out = visit(Source::Editor, check, ptr::null_mut(), None, text.len());
    let Some(editor) = out.editor else {
        return false;
    };
    if out.answer != 0
        || editor.blank()
        || host::closing()
        || check.is_some_and(|f| f(ptr::null_mut()) < 0)
    {
        return false;
    }
    let draft = editor.text();
    text[..draft.len()].copy_from_slice(draft);
    text[draft.len()] = 0;
    true
}

pub(crate) fn modal_live(source: &mut dyn Updating, focus: &mut i32) -> i32 {
    try_modal_live(source, focus).unwrap_or(BACK)
}

/// Keep an explicit Back distinct from a missing window, interrupted
/// refresh or failed draw when a menu action would send a peer vote.
pub(crate) fn try_modal_live(source: &mut dyn Updating, focus: &mut i32) -> Option<i32> {
    let out = show_dialog(
        Source::Updating(RefCell::new(source), *focus),
        None,
        ptr::null_mut(),
        None,
    );
    if let Some(cursor) = out.cursor {
        *focus = cursor.focus
    }
    (!out.interrupted).then_some(out.answer)
}
pub(crate) fn bind(dialog: &Dialog<'_>, focus: i32, device: u32) -> i32 {
    let Some(mut capture) = host::begin_capture(device) else {
        return BACK;
    };
    show_dialog(
        Source::Native(dialog, focus, Adjustment::IDLE),
        None,
        ptr::null_mut(),
        Some(&mut capture),
    )
    .answer
}
pub(crate) fn modal(dialog: &Dialog<'_>, focus: &mut i32) -> i32 {
    adjust(dialog, focus).0
}
pub(crate) fn adjust(dialog: &Dialog<'_>, focus: &mut i32) -> (i32, Adjustment) {
    let out = show_dialog(
        Source::Native(dialog, *focus, Adjustment::IDLE),
        None,
        ptr::null_mut(),
        None,
    );
    if let Some(cursor) = out.cursor {
        *focus = cursor.focus
    }
    (
        out.answer,
        out.cursor.map_or(Adjustment::IDLE, |c| c.changes),
    )
}
pub(crate) fn compare(look: &mut i32, texture: &mut i32) -> i32 {
    comparison::compare(look, texture, false, None)
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_panel_pc_guide() {
    if !active() {
        modal(&dialogs::guide::dialog(), &mut 0);
    }
}
pub fn click() {
    #[cfg(not(feature = "module-tests"))]
    crate::mixer_ffi::fc_panel_click();
    #[cfg(feature = "module-tests")]
    crate::mixer_ffi::feedback();
}
