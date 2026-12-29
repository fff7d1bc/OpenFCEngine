//! Inbound menu records for independent C layout fixtures.
//! Convert only the visible rows and the selected arm. The refresh and
//! resize callbacks may replace any caption between visits.
use super::{Check, Handle, Label, Source, dialogs, show_dialog};
use crate::{
    dialogs::{Control, Dialog, Page, navigation::Adjustment},
    panel::{BACK, MAX_ROWS},
    profile::settings::Pad,
};
use core::{ffi::CStr, ptr};

#[repr(C)]
pub(super) struct Menu {
    pub title: Label,
    pub body: Label,
    pub rows: i32,
    pub focus: i32,
    pub labels: [Label; MAX_ROWS],
    pub inactive: u32,
}
#[repr(C)]
struct Display {
    width: i32,
    height: i32,
    first_hd: i32,
    locked: i32,
    aspect: Label,
    status: Label,
    pickers: u32,
    descriptions: *const Label,
    brightness: i32,
}
#[repr(C)]
struct Audio {
    step: [i32; 3],
    dragging: i32,
    position: i32,
}
#[repr(C)]
union Selection {
    selected: i32,
    camera: u32,
    status: Label,
    display: *const Display,
    audio: *mut Audio,
}
#[repr(C)]
pub(super) struct Settings {
    cells: i32,
    row: [Label; MAX_ROWS],
    hints: *const Label,
    resized: Option<extern "C" fn(Handle)>,
    page: i32,
    selection: Selection,
}
#[repr(C)]
struct Device {
    instance: u32,
    ordinal: i32,
    count: i32,
    connected: i32,
    start: i32,
    held: u32,
    buttons: u32,
    horizontal: i32,
    vertical: i32,
    stick: i32,
    right_stick: i32,
    percent: [i32; 6],
    name: [u8; 32],
    input: [u8; 56],
}
#[repr(C)]
struct Keyboard {
    names: [[[u8; 16]; 14]; 2],
    players: u32,
    shared: [u32; 2],
}
#[repr(C)]
pub(super) struct Controls {
    page: i32,
    direct: i32,
    report_shortcut: i32,
    listening: i32,
    follow_auto: i32,
    report_f9: i32,
    layout: *const Pad,
    info: *const Device,
    keyboard: *const Keyboard,
}
fn line(bytes: &[u8]) -> &[u8] {
    CStr::from_bytes_until_nul(bytes)
        .unwrap_or_default()
        .to_bytes()
}
impl Controls {
    pub(super) fn view(&self) -> Option<dialogs::Controls<'_>> {
        let page = match self.page {
            0 => Control::Home,
            1 => Control::Preset,
            2 => Control::Test,
            3 => Control::Pause,
            4 => Control::Keyboard,
            5 => Control::Remap,
            6 => Control::Sticks,
            _ => return None,
        };
        let mut v = dialogs::Controls {
            page,
            direct: self.direct != 0,
            report_shortcut: self.report_shortcut != 0,
            listening: self.listening != 0,
            follow_auto: self.follow_auto != 0,
            report_f9: self.report_f9 != 0,
            ..dialogs::Controls::default()
        };
        // SAFETY: the frontend lends the optional controller and keyboard
        // records for one synchronous visit on this thread.
        unsafe {
            if let Some(p) = self.layout.as_ref() {
                v.bindings = p.binding;
                v.deadzone = p.deadzone;
                v.left = p.left;
                v.right = p.right;
            }
            if let Some(p) = self.info.as_ref() {
                v.info = dialogs::Device {
                    instance: p.instance,
                    count: p.count,
                    connected: p.connected != 0,
                    start: p.start != 0,
                    held: p.held,
                    buttons: p.buttons,
                    stick: p.stick,
                    right_stick: p.right_stick,
                    percent: p.percent,
                    input: line(&p.input),
                }
            } else if page == Control::Test {
                return None;
            }
            if let Some(k) = self.keyboard.as_ref() {
                v.keys = dialogs::Keys {
                    players: k.players,
                    shared: k.shared,
                    names: core::array::from_fn(|p| core::array::from_fn(|i| line(&k.names[p][i]))),
                }
            }
        }
        Some(v)
    }
}
/// Constructed only from a synchronous C entry point. The caller retains
/// the menu and all active records until that function returns.
#[derive(Clone, Copy)]
pub(super) struct Legacy {
    pub menu: *mut Menu,
    pub settings: *const Settings,
    pub controls: *const Controls,
}
impl Legacy {
    fn label(&self, p: Label) -> &[u8] {
        if p.is_null() {
            return b"";
        }
        // SAFETY: non-null captions are terminated strings borrowed from
        // the current visit. The borrow cannot cross refresh or resize.
        unsafe { CStr::from_ptr(p) }.to_bytes()
    }
    fn lines(&self, text: *const Label, rows: i32) -> Option<[&[u8]; MAX_ROWS]> {
        if text.is_null() {
            return None;
        }
        Some(core::array::from_fn(|i| {
            if i < rows as usize {
                // SAFETY: the selected page supplies exactly rows entries.
                self.label(unsafe { *text.add(i) })
            } else {
                b""
            }
        }))
    }
    pub fn snapshot(&self) -> Option<(Dialog<'_>, i32, Adjustment)> {
        // SAFETY: only called inside a visit. The caller validates rows
        // below before walking any variable-length array. The page tag
        // selects the one initialized member of the C union.
        unsafe {
            let p = self.menu.as_ref()?;
            if !(1..=MAX_ROWS as i32).contains(&p.rows) {
                return None;
            }
            let mut d = Dialog {
                title: self.label(p.title),
                body: self.label(p.body),
                rows: p.rows,
                inactive: p.inactive,
                ..Dialog::default()
            };
            for i in 0..p.rows as usize {
                d.labels[i] = self.label(p.labels[i])
            }
            let mut changes = Adjustment::IDLE;
            if let Some(v) = self.controls.as_ref() {
                d.page = Page::Control(v.view()?)
            }
            if let Some(v) = self.settings.as_ref() {
                d.cells = v.cells;
                for i in 0..p.rows as usize {
                    if !v.row[i].is_null() {
                        d.values[i] = Some(self.label(v.row[i]))
                    }
                }
                d.hints = self.lines(v.hints, p.rows);
                d.page = match v.page {
                    0 => Page::Rows,
                    1 => Page::Picker(v.selection.selected),
                    2 => Page::Home(self.label(v.selection.status)),
                    3 => {
                        let display = v.selection.display.as_ref()?;
                        Page::Display(dialogs::Display {
                            width: display.width,
                            height: display.height,
                            first_hd: display.first_hd,
                            locked: display.locked != 0,
                            aspect: self.label(display.aspect),
                            status: self.label(display.status),
                            pickers: display.pickers,
                            descriptions: self.lines(display.descriptions, p.rows),
                            brightness: display.brightness,
                        })
                    }
                    4 => {
                        let audio = v.selection.audio.as_ref()?;
                        changes.dragging = audio.dragging;
                        changes.level = audio.position;
                        Page::Audio(audio.step)
                    }
                    6 => Page::Camera(v.selection.camera),
                    _ => return None,
                }
            }
            Some((d, p.focus, changes))
        }
    }
    pub fn publish(&self, focus: i32, changes: Adjustment) {
        // SAFETY: no snapshot survives this write. These output fields
        // belong to the caller's menu, audio draft.
        unsafe {
            (*self.menu).focus = focus;
            if let Some(v) = self.settings.as_ref()
                && v.page == 4
            {
                let audio = v.selection.audio;
                (*audio).dragging = changes.dragging;
                (*audio).position = changes.level
            }
        }
    }
    pub fn resize(&self, context: Handle) {
        // SAFETY: copy the selected callback before it may update settings.
        if let Some(callback) = unsafe { self.settings.as_ref() }.and_then(|v| v.resized) {
            callback(context)
        }
    }
}

fn visit(
    menu: *mut Menu,
    settings: *const Settings,
    controls: *const Controls,
    check: Check,
    context: Handle,
    device: Option<u32>,
) -> i32 {
    let old = Legacy {
        menu,
        settings,
        controls,
    };
    if let Some(id) = device {
        let Some(mut capture) = super::host::begin_capture(id) else {
            return BACK;
        };
        show_dialog(Source::Legacy(old), check, context, Some(&mut capture)).answer
    } else {
        show_dialog(Source::Legacy(old), check, context, None).answer
    }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_panel_show(menu: *mut Menu) -> i32 {
    visit(menu, ptr::null(), ptr::null(), None, ptr::null_mut(), None)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_panel_settings(
    menu: *mut Menu,
    settings: *const Settings,
    check: Check,
    context: Handle,
) -> i32 {
    visit(menu, settings, ptr::null(), check, context, None)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_panel_controls(
    menu: *mut Menu,
    controls: *const Controls,
    check: Check,
    context: Handle,
) -> i32 {
    if controls.is_null() {
        return BACK;
    }
    visit(menu, ptr::null(), controls, check, context, None)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_panel_bind_input(
    menu: *mut Menu,
    controls: *const Controls,
    device: u32,
) -> i32 {
    visit(
        menu,
        ptr::null(),
        controls,
        None,
        ptr::null_mut(),
        Some(device),
    )
}
