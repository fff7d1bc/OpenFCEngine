//! The desktop thread owns the selected controller and its standby
//! devices. A settings scan can keep a separate SDL reference alive
//! across shutdown and restart without publishing gameplay input.
use crate::{
    exclusive::State,
    input::{
        controller::{
            Frame, Gate, Keys, Mode, Output, State as Held,
            layout::OFF,
            monitor::Capture,
            routing::{Devices, Pointer, Sample, Sources, Watch},
        },
        scan::Scan,
    },
    profile::settings::Pad,
    sdl_ffi::{
        events::controller as events,
        gamepad::{self, Controller, Subsystem, inbox},
        ticks,
        video::*,
    },
};
use alloc::vec::Vec;
use core::{ffi::c_void, mem};

pub(crate) use crate::input::controller::monitor::{Info, Meter};
mod exports;
mod pump;
mod scan;

struct Standby {
    device: Controller,
    id: u32,
    ready: bool,
}

struct Options {
    requested: bool,
    direct: bool,
    choice: u32,
    layout: Pad,
    report: Scan,
}
impl Default for Options {
    fn default() -> Self {
        Self {
            requested: false,
            direct: false,
            choice: 0,
            layout: Pad::PRESETS[0],
            report: Scan::F8,
        }
    }
}
impl Options {
    fn sample(&self, mode: Mode, input: Sample) -> Frame {
        Frame {
            axes: input.axes,
            buttons: input.buttons,
            layout: self.layout,
            mode,
            direct: self.direct,
            report: self.report.0 as u8,
        }
    }
    fn selection(&self) -> &'static str {
        if self.choice == 0 { "auto" } else { "session" }
    }
    fn log(&self, change: &str, device: &Controller) {
        let mut name = device.name();
        let size = name.iter().position(|&b| b == 0).unwrap();
        for byte in &mut name[..size] {
            if *byte == b' ' {
                *byte = b'_'
            }
        }
        crate::log!(
            "controller connection={} device={} type={} instance={} name={}",
            change,
            self.selection(),
            device.kind(),
            device.id(),
            core::str::from_utf8(&name[..size]).unwrap()
        );
    }
}

struct Adapter {
    device: Option<Controller>,
    others: Vec<Standby>,
    id: u32,
    window: *mut c_void,
    window_id: u32,
    mode: Mode,
    held: Held,
    keys: Keys,
    actions: u32,
    click: bool,
    click_sources: Sources,
    pointer: Pointer,
    last: u64,
    scanned: u64,
    // Release the subsystem only after all open devices.
    _owner: Subsystem,
}
// SAFETY: the desktop thread is the sole caller of adapter functions.
// The watch may run on another thread but accesses only the gamepad inbox.
unsafe impl Send for Adapter {}

#[derive(Default)]
struct Input {
    options: Options,
    active: Option<Adapter>,
    scanner: Option<scan::Scanner>,
}
static INPUT: State<Option<Input>> = State::new(None);
fn with<T>(f: impl FnOnce(&mut Input) -> T) -> T {
    INPUT
        .try_with(|input| f(input.get_or_insert_default()))
        .expect("nested controller operation")
}

impl Input {
    fn shutdown(&mut self) {
        if let Some(mut pad) = self.active.take() {
            gamepad::unlisten();
            pad.release();
            gamepad::discard_presses();
            pad.close();
            drop(pad);
            inbox(|w| *w = Watch::default());
        }
    }
    fn start(&mut self, window: *mut c_void) -> i32 {
        if !self.options.requested && !gamepad::requested() {
            self.shutdown();
            return 0;
        }
        if window.is_null() {
            self.shutdown();
            return -1;
        }
        // Acquire the replacement reference first. Failure leaves the
        // working adapter intact; a successful restart keeps IDs stable.
        let Some(owner) = Subsystem::acquire() else {
            return -1;
        };
        self.shutdown();
        let (mut width, mut height) = (0, 0);
        // SAFETY: startup supplies a live window on its owning thread.
        let (window_id, focused) = unsafe {
            let id = SDL_GetWindowID(window);
            let focused = SDL_GetWindowFlags(window) & 0x200 != 0;
            SDL_GetWindowSize(window, &mut width, &mut height);
            (id, focused)
        };
        inbox(|w| {
            *w = Watch {
                window: window_id,
                focused,
                ..Watch::default()
            }
        });
        self.active = Some(Adapter {
            device: None,
            others: Vec::new(),
            id: 0,
            window,
            window_id,
            mode: Mode::Off,
            held: Held::default(),
            keys: Keys::default(),
            actions: 0,
            click: false,
            click_sources: Sources::default(),
            pointer: Pointer(f64::from(width) / 2., f64::from(height) / 2.),
            last: ticks(),
            scanned: 0,
            _owner: owner,
        });
        if !gamepad::listen() {
            self.shutdown();
            return -1;
        }
        self.active.as_mut().unwrap().open(&self.options);
        1
    }
}

pub(crate) fn initialize(window: *mut c_void) -> i32 {
    with(|d| d.start(window))
}
pub(crate) fn shutdown() {
    with(Input::shutdown)
}
pub(crate) fn enabled() -> bool {
    with(|d| d.active.is_some())
}
pub(crate) fn connected() -> bool {
    with(|d| d.active.as_ref().is_some_and(Adapter::connected))
}
pub(crate) fn request(on: bool) {
    with(|d| d.options.requested = on)
}
pub(crate) fn direct() -> bool {
    with(|d| d.options.direct)
}
pub(crate) fn choice() -> u32 {
    with(|d| d.options.choice)
}
pub(crate) fn report_key() -> Scan {
    with(|d| d.options.report)
}
pub(crate) fn reserve_f8(gameplay: bool) {
    with(|d| d.options.report = if gameplay { Scan::F9 } else { Scan::F8 })
}
pub(crate) fn report_shortcut() -> bool {
    with(|d| d.active.is_some() && (!d.options.direct || d.options.layout.report_chord()))
}
pub(crate) fn layout() -> Pad {
    with(|d| d.options.layout)
}
pub(crate) fn apply(layout: Pad) -> bool {
    if layout.unbound().is_none() {
        return false;
    }
    with(|d| {
        if layout != d.options.layout {
            d.options.layout = layout;
            if d.options.direct
                && let Some(pad) = &mut d.active
            {
                pad.disarm()
            }
        }
        true
    })
}
pub(crate) fn configure(direct: bool, device: u32) {
    with(|d| {
        let changed = device != d.options.choice;
        if !changed && direct == d.options.direct {
            return;
        }
        d.options.direct = direct;
        d.options.choice = device;
        let Some(pad) = &mut d.active else { return };
        pad.disarm();
        if changed {
            pad.close();
            pad.open(&d.options)
        } else if let Some(device) = &pad.device {
            device.seed()
        }
    })
}
pub(crate) fn menu_focus(keyboard: bool) {
    with(|d| {
        if let Some(pad) = &mut d.active {
            pad.held.navigate = keyboard
        }
    })
}
pub(crate) fn pump(mode: Mode) {
    advance(mode, false)
}
pub(crate) fn begin_play() {
    advance(Mode::Play, true)
}
fn advance(mode: Mode, begin: bool) {
    with(|d| {
        if let Some(pad) = &mut d.active {
            pad.pump(&d.options, mode, begin)
        }
    })
}
pub(crate) fn actions(mode: Option<Mode>) -> u32 {
    with(|d| {
        let Some(pad) = &d.active else { return 0 };
        if mode.is_some_and(|m| m != pad.mode) || pad.actions == 0 {
            return 0;
        }
        // Focus loss and disconnection invalidate the sample immediately,
        // even in the interval before the next SDL pump.
        if inbox(|w| w.publish()) {
            pad.actions
        } else {
            0
        }
    })
}
pub(crate) fn shared_click(from_pad: bool, down: bool, held: bool) -> bool {
    with(|d| {
        d.active.as_mut().is_some_and(|p| {
            p.mode == Mode::Setup && p.click_sources.consume(from_pad, down, held, true)
        })
    })
}
pub(crate) fn shared_release(scan: Scan, from_pad: bool, down: bool, held: bool) -> bool {
    // A physical key may remain held through a controller restart.
    static KEYS: State<[Sources; 512]> = State::new([Sources::EMPTY; 512]);
    KEYS.try_with(|keys| {
        keys.get_mut(scan.0 as usize)
            .is_some_and(|s| s.consume(from_pad, down, held, false))
    })
    .expect("nested key source tracking")
}
pub(crate) use scan::{cycle, monitor, preview, scan_begin, scan_end};
pub(crate) fn capture(device: u32) -> Option<Capture> {
    let info = scan::describe(device);
    if !info.connected {
        return None;
    }
    let capture = Capture::begin(&info);
    gamepad::discard_sampled(capture.instance);
    Some(capture)
}
