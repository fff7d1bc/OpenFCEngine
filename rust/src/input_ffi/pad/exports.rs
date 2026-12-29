//! The desktop fixtures exchange controller snapshots by C value.
#[cfg(feature = "module-tests")]
use super::*;
#[cfg(feature = "module-tests")]
use crate::sdl_ffi::events::Event;

#[cfg(feature = "module-tests")]
fn mode(number: i32) -> Option<Mode> {
    Some(match number {
        0 => Mode::Off,
        1 => Mode::Menu,
        2 => Mode::Panel,
        3 => Mode::Play,
        4 => Mode::Results,
        5 => Mode::Setup,
        6 => Mode::Remap,
        7 => Mode::Test,
        8 => Mode::Loading,
        _ => return None,
    })
}

#[cfg(all(windows, feature = "module-tests"))]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_prepare_drivers() -> i32 {
    gamepad::prepare_drivers().into()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_init(window: *mut c_void) -> i32 {
    initialize(window)
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_shutdown() {
    shutdown()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_request(on: i32) {
    request(on != 0)
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_enabled() -> i32 {
    enabled().into()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_connected() -> i32 {
    connected().into()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_direct() -> i32 {
    direct().into()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_choice() -> u32 {
    choice()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_configure(direct: i32, device: u32) {
    configure(direct != 0, device)
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_pad_set_layout(next: *const Pad) -> i32 {
    // SAFETY: the live draft is a complete layout or null.
    unsafe { next.as_ref() }.copied().is_some_and(apply).into()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_pad_get_layout(out: *mut Pad) {
    if !out.is_null() {
        // SAFETY: copy the snapshot to caller-provided storage.
        unsafe { out.write(layout()) }
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_report_shortcut() -> i32 {
    report_shortcut().into()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_report_key() -> u32 {
    report_key().0
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_reserve_f8(gameplay: i32) {
    reserve_f8(gameplay != 0)
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_actions_for(number: i32) -> u32 {
    mode(number).map_or(0, |m| actions(Some(m)))
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_begin_play() {
    begin_play()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_pump(number: i32) {
    pump(mode(number).unwrap_or_default())
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_pad_sent_key(key: *const c_void) -> i32 {
    // SAFETY: the session supplies a live SDL_KeyboardEvent.
    unsafe { events::key_source(key).1.into() }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_pad_shared_click(button: *const c_void, held: i32) -> i32 {
    // SAFETY: the setup caller supplies an SDL_MouseButtonEvent.
    let (source, down) = unsafe { events::button_source(button) };
    shared_click(source, down, held != 0).into()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_scan_begin() -> i32 {
    scan_begin().into()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_scan_end() {
    scan_end()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pad_cycle(id: u32, direction: i32) -> u32 {
    cycle(id, direction)
}

#[cfg(feature = "module-tests")]
#[repr(C)]
struct Reading {
    instance: u32,
    ordinal: i32,
    count: i32,
    connected: i32,
    start_held: i32,
    held: u32,
    buttons: u32,
    horizontal: i32,
    vertical: i32,
    stick_active: i32,
    right_stick_active: i32,
    percent: [i32; 6],
    name: [u8; 32],
    input: [u8; 56],
}
#[cfg(feature = "module-tests")]
impl From<Info> for Reading {
    fn from(v: Info) -> Self {
        fn caption<const N: usize>(text: &core::ffi::CStr) -> [u8; N] {
            let mut field = [0; N];
            let bytes = text.to_bytes();
            field[..bytes.len()].copy_from_slice(bytes);
            field
        }
        Self {
            instance: v.instance,
            ordinal: v.ordinal,
            count: v.count,
            connected: v.connected.into(),
            start_held: v.start_held.into(),
            held: v.held,
            buttons: v.buttons,
            horizontal: v.horizontal,
            vertical: v.vertical,
            stick_active: v.stick_active,
            right_stick_active: v.right_stick_active,
            percent: v.percent,
            name: caption(v.name()),
            input: caption(v.input()),
        }
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_pad_preview(id: u32, zone: i32, out: *mut Reading) {
    if !out.is_null() {
        // SAFETY: the settings caller provides space for the complete reading.
        unsafe { out.write(scan::preview(id, zone).into()) }
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_pad_monitor(
    id: u32,
    zone: i32,
    role: i32,
    meter: *mut Meter,
    out: *mut Reading,
) {
    if !out.is_null() {
        // SAFETY: either no history or an initialized meter unique to this
        // device preview. The output is separate and may be uninitialized.
        let result = monitor(id, zone, role, unsafe { meter.as_mut() });
        unsafe { out.write(result.into()) }
    }
}

#[cfg(feature = "module-tests")]
mod fixture {
    use super::*;
    #[unsafe(no_mangle)]
    extern "C" fn fc_pad_menu_focus(keyboard: i32) {
        menu_focus(keyboard != 0)
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_pad_actions() -> u32 {
        actions(None)
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_pad_count() -> i32 {
        scan::count()
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_pad_device(ordinal: i32) -> u32 {
        scan::at(ordinal)
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_pad_describe(id: u32, out: *mut Reading) {
        if !out.is_null() {
            // SAFETY: the driver fixture owns this output.
            unsafe { out.write(scan::describe(id).into()) }
        }
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_pad_sent_press(event: *const Event) -> i32 {
        // SAFETY: the driver fixture supplies one complete event.
        (unsafe { (*event).sent_press() }).into()
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_pad_shared_release(key: *const c_void, held: i32) -> i32 {
        // SAFETY: the driver fixture supplies a keyboard transition.
        let (scan, source, down) = unsafe { events::key_source(key) };
        shared_release(Scan(scan), source, down, held != 0).into()
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_pad_capture_begin(out: *mut Capture, id: u32) -> i32 {
        if out.is_null() {
            return 0;
        }
        let result = capture(id);
        let ok = result.is_some();
        // SAFETY: the output is a writable fixture capture record.
        unsafe { out.write(result.unwrap_or_default()) }
        ok.into()
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_pad_capture_event(current: *mut Capture, event: *const Event) -> i32 {
        // SAFETY: the fixture supplies initialized, independent records.
        if current.is_null() || event.is_null() {
            return -1;
        }
        unsafe { (*current).read((*event).change(false)) }
    }
    #[unsafe(no_mangle)]
    extern "C" fn probe_pad_bindings(layout: Pad, held: u32, results: i32) -> u32 {
        if results != 0 {
            layout.board_action(held)
        } else {
            layout.buttons(held)
        }
    }
}
