//! Desktop UI fixture observations. Copy the selected row while the
//! synchronous visit is active, never retain an engine string or cursor.
use super::{
    raw::{Controls, Legacy, Menu, Settings},
    *,
};
use crate::{
    dialogs::{
        Replay, Screen,
        paint::{Frame, Paint},
    },
    render::output::Pixels,
    sdl_ffi::video::Rect,
};
use core::ffi::CStr;

fn rect(b: dialogs::Rect) -> Rect {
    Rect {
        x: b.x,
        y: b.y,
        w: b.w,
        h: b.h,
    }
}
fn copied<const N: usize>(s: &[u8]) -> [u8; N] {
    let mut buffer = [0; N];
    let length = s.len().min(N - 1);
    buffer[..length].copy_from_slice(&s[..length]);
    buffer
}
#[repr(C)]
struct Row {
    title: [u8; 192],
    body: [u8; 192],
    label: [u8; 96],
    value: [u8; 96],
    hint: [u8; 160],
    status: [u8; 192],
    rows: i32,
    focus: i32,
    inactive: u32,
    page: i32,
    has_value: i32,
    details: i32,
    cycle: u32,
    listening: i32,
    bounds: Rect,
    row_y: i32,
    step: i32,
    radius: i32,
    left: i32,
    right: i32,
}
#[repr(C)]
#[derive(Default)]
struct Cache {
    renderer: Handle,
    art: Handle,
    font: Handle,
    fit: Rect,
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_panel_cache() -> Cache {
    let (renderer, art, font, fit) = draw::snapshot();
    Cache {
        renderer,
        art,
        font,
        fit,
    }
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_panel_pad() -> i32 {
    host::pad_hints().into()
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_panel_painted() -> i32 {
    // SAFETY: every observation runs from this live UI callback.
    unsafe { current(|v| v.painted.get()) }
        .unwrap_or(false)
        .into()
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_panel_fit(w: i32, h: i32) -> Rect {
    rect(dialogs::layout::fit(Pixels { w, h }))
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_panel_row(row: i32) -> Row {
    // SAFETY: called by the synchronous fixture pump while a panel is open.
    unsafe {
        current(|live| {
            live.view(|d| {
                let c = live.cursor.get();
                let layout = c.layout;
                let mut status: &[u8] = b"";
                let mut cycle = 0;
                let mut details = false;
                let page = match &d.page {
                    Page::Message => -1,
                    Page::Control(_) => -2,
                    Page::Guide => -3,
                    Page::Rows => 0,
                    Page::Picker(_) => 1,
                    Page::Home(_) => 2,
                    Page::Display(v) => {
                        status = v.status;
                        details = v.descriptions.is_some();
                        3
                    }
                    Page::Audio(_) => 4,
                    Page::Replay(v) => {
                        status = v.status.unwrap_or_default();
                        5
                    }
                    Page::Camera(mask) => {
                        cycle = *mask;
                        6
                    }
                    Page::Network => 7,
                    Page::Join(_) => 8,
                    Page::Keypad(_) => 10,
                    Page::Results => 11,
                    Page::Lobby(v) => {
                        status = v.status;
                        9
                    }
                };
                Row {
                    title: copied(d.title),
                    body: copied(d.body),
                    label: copied(d.label(row)),
                    value: copied(d.value(row).unwrap_or_default()),
                    hint: copied(d.hint(row)),
                    status: copied(status),
                    rows: d.rows,
                    focus: c.focus,
                    inactive: d.inactive,
                    page,
                    has_value: d.value(row).is_some().into(),
                    details: details.into(),
                    cycle,
                    listening: d.controls().is_some_and(|v| v.listening).into(),
                    bounds: rect(d.rect(row)),
                    row_y: layout.row_y,
                    step: layout.step,
                    radius: layout.radius,
                    left: layout.columns.left,
                    right: layout.columns.right,
                }
            })
        })
    }
    .flatten()
    .expect("query outside an open dialog")
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_hit(x: f32, y: f32, window: Handle, logical: *mut f64) -> i32 {
    let Some((size, output)) = input::sizes(window) else {
        return -1;
    };
    let (x, y) = dialogs::layout::pointer(size, output, x, y);
    // SAFETY: the fixture supplies optional output storage for one double.
    unsafe {
        if !logical.is_null() {
            logical.write(x)
        }
        current(|v| v.view(|d| v.cursor.get().layout.hit(d, x, y)))
    }
    .flatten()
    .unwrap_or(-1)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_reverse(
    menu: *mut Menu,
    settings: *const Settings,
    row: i32,
    x: f64,
) -> i32 {
    if menu.is_null() {
        return unsafe { current(|v| v.view(|d| v.cursor.get().layout.direction(d, row, x) < 0)) }
            .flatten()
            .unwrap_or(false)
            .into();
    }
    let old = Legacy {
        menu,
        settings,
        controls: ptr::null(),
    };
    let (d, ..) = old.snapshot().unwrap();
    (dialogs::layout::Layout::new(&d)
        .unwrap()
        .direction(&d, row, x)
        < 0)
    .into()
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_note(text: *mut u8, len: usize, check: Check) -> i32 {
    if text.is_null() {
        return 0;
    }
    // SAFETY: caller lends this writable byte buffer for the visit.
    note(unsafe { core::slice::from_raw_parts_mut(text, len) }, check).into()
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_wrap(text: Label, lines: *mut [u8; 55]) -> i32 {
    // SAFETY: six writable rows of 55 bytes match the display alphabet.
    let (rows, n) = dialogs::note::wrap(unsafe { CStr::from_ptr(text) }.to_bytes());
    for (i, s) in rows[..n].iter().enumerate() {
        unsafe { lines.add(i).write(copied(s)) }
    }
    n as i32
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_review(
    time: extern "C" fn(u32) -> u64,
    position: *mut i32,
) -> i32 {
    let mut p = Panel::new(c"REPLAY PAUSED", c"TICK 10", &[c"RESUME"]);
    let mut track = panel::Track::new(time);
    let mut v = Values::replay(panel::Replay::Review {
        note: None,
        warning: None,
        clock: c"00:50 / 01:40",
        progress: 500,
        marks: &[],
        track: &mut track,
    });
    v.hints = Some(&[c"TEST"]);
    let result = settings(&mut p, &mut v, None);
    // SAFETY: the fixture holds one writable output integer.
    unsafe { position.write(track.position) }
    result
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_storage(menu: *mut Menu, selected: i32) -> i32 {
    let old = Legacy {
        menu,
        settings: ptr::null(),
        controls: ptr::null(),
    };
    let (mut d, mut focus, _) = old.snapshot().unwrap();
    d.page = Page::Replay(Replay {
        screen: Screen::Storage,
        selected,
        ..Replay::default()
    });
    modal(&d, &mut focus)
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_panel_replay_compare(look: i32, texture: i32, check: Check) -> i32 {
    comparison::replay(look, texture, check)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_compare(look: *mut i32, texture: *mut i32) -> i32 {
    // SAFETY: both independent drafts are writable throughout the visit.
    unsafe { comparison::compare(&mut *look, &mut *texture, true, None) }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_visit(
    menu: *mut Menu,
    settings: *const Settings,
    window: Handle,
    renderer: Handle,
    run: extern "C" fn(Handle, Handle),
) {
    let source = Source::Legacy(Legacy {
        menu,
        settings,
        controls: ptr::null(),
    });
    let (mut cursor, _) = source.initial().unwrap();
    cursor.layout.row_y = 240;
    cursor.layout.top = 162;
    let live = Live {
        source,
        cursor: Cell::new(cursor),
        painted: Cell::new(false),
        editor: Cell::new(Draft::new(1)),
        capture: Cell::new(false),
    };
    let _guard = install(&live).unwrap();
    run(window, renderer)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_focus(focus: i32) {
    unsafe {
        current(|v| {
            let mut cursor = v.cursor.get();
            cursor.focus = focus;
            v.publish(cursor)
        })
    }
    .unwrap();
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_pause(window: Handle) -> i32 {
    pause_ffi::draw_pause(window, Some(draw::overlay)).into()
}

#[repr(C)]
struct Columns {
    step: i32,
    names: i32,
    cells: i32,
    name: i32,
    left: i32,
    center: i32,
    right: i32,
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_columns(menu: *mut Menu, settings: *const Settings) -> Columns {
    let old = Legacy {
        menu,
        settings,
        controls: ptr::null(),
    };
    let (d, ..) = old.snapshot().unwrap();
    let c = dialogs::layout::Layout::new(&d).unwrap().columns;
    Columns {
        step: c.step,
        names: c.names,
        cells: c.cells,
        name: c.name,
        left: c.left,
        center: c.center,
        right: c.right,
    }
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_panel_glyph(c: u8) -> i32 {
    dialogs::font::glyph(c).is_some().into()
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_panel_topics() -> i32 {
    dialogs::guide::TOPICS.len() as i32
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_box(view: *const Controls, row: i32) -> Rect {
    if view.is_null() {
        return rect(dialogs::guide::dialog().rect(row));
    }
    let old = Legacy {
        menu: ptr::null_mut(),
        settings: ptr::null(),
        controls: view,
    };
    // SAFETY: the controls fixture supplies its active records during this call.
    let page = unsafe { &*old.controls }.view().unwrap().page;
    rect(dialogs::layout::controls(page, row))
}
fn full() -> Rect {
    Rect {
        x: 0,
        y: 0,
        w: 1280,
        h: 960,
    }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_panel_render(
    renderer: Handle,
    menu: *mut Menu,
    values: *const Settings,
    controls: *const Controls,
    topic: i32,
    connected: i32,
) {
    let old = Legacy {
        menu,
        settings: values,
        controls,
    };
    let (d, focus, changes) = if menu.is_null() {
        (dialogs::guide::dialog(), topic, Adjustment::IDLE)
    } else {
        old.snapshot().unwrap()
    };
    let mut cursor = Cursor::begin(&d, focus, changes).unwrap();
    cursor.focus = focus;
    cursor.topic = topic.min(d.rows - 2).max(0);
    let frame = Frame {
        dialog: &d,
        cursor: &cursor,
        connected: connected != 0,
        build: b"OpenFCEngine",
    };
    assert!(draw::canvas(renderer, full(), |brush| {
        if values.is_null() {
            Paint(brush).draw(&frame)
        } else {
            let mut cursor = cursor;
            cursor.layout.row_y = 12;
            Paint(brush).row(
                &Frame {
                    cursor: &cursor,
                    ..frame
                },
                0,
            )
        }
    }))
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_pad_diagram(renderer: Handle, view: *const Controls) {
    let v = unsafe { &*view }.view().unwrap();
    assert!(draw::canvas(renderer, full(), |brush| Paint(brush).gamepad(&v, 0)))
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_pad_callout(
    renderer: Handle,
    side: i32,
    row: i32,
    cap: Label,
    action: Label,
    on: i32,
    color: u32,
) {
    // SAFETY: captions are terminated literals retained by the fixture.
    let (cap, action) = unsafe { (CStr::from_ptr(cap), CStr::from_ptr(action)) };
    assert!(draw::canvas(renderer, full(), |brush| Paint(brush)
        .callout(
            side < 0,
            row as usize,
            cap.to_bytes(),
            action.to_bytes(),
            on != 0,
            color
        )))
}

/// Exercise the real screenshot transaction with caller-owned SDL surfaces.
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_save_screenshots(
    first: *mut crate::sdl_ffi::video::Surface,
    label: Label,
    other: *mut crate::sdl_ffi::video::Surface,
    other_label: Label,
) -> i32 {
    if label.is_null() || (!other.is_null() && other_label.is_null()) {
        return 0;
    }
    // SAFETY: the desktop fixture lends each surface and terminated label
    // through this call. Ignore the second label when there is no pair.
    unsafe {
        screenshots::save(
            (first, CStr::from_ptr(label)),
            (!other.is_null()).then(|| (other, CStr::from_ptr(other_label))),
        )
        .into()
    }
}
