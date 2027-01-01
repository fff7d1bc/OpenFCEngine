//! The desktop driver edits the same draft type as the real panels.
//! Give it copies of the live settings, never a pointer into the UI.
use super::*;

#[unsafe(no_mangle)]
extern "C" fn fc_test_confirm() -> i32 {
    let mut panel = Panel::new(c"CONFIRM", c"", &[c"YES", c"NO"]);
    panel.focus = 1;
    choose(panel)
}

const _: () = assert!(size_of::<Options>() == 84);

#[unsafe(no_mangle)]
extern "C" fn fc_test_preferences(paused: i32) {
    preferences(paused != 0)
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_options() -> Options {
    Options::default()
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_changed(initial: Options, draft: Options) -> i32 {
    draft.changed(initial, prefs::forced()).into()
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_gamepad(o: &mut Options) {
    controls::options(o)
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_sticks(layout: &mut crate::profile::settings::Pad) {
    controls::sticks(layout)
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_buttons(layout: &mut crate::profile::settings::Pad, device: u32) {
    controls::remap(layout, device)
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_restore_camera() {
    prefs::restore_camera()
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_restore_mix() {
    prefs::restore_mix()
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_writable(enabled: i32) {
    let store = (enabled != 0).then(|| Store::open(false).unwrap());
    ui(|u| u.ordinary = store)
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_pending(mask: u32) {
    ui(|u| u.ordinary.as_mut().unwrap().unrecovered = mask)
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_speech(level: i32) {
    ui(|u| u.settings.speech = level)
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_target(h: i32, a: i32, saved: i32) {
    ui(|u| {
        u.settings.applied = [h, a];
        if saved != 0 {
            u.settings.scene = [h, a];
        }
    })
}
#[repr(C)]
struct Live {
    scene: [i32; 2],
    applied: [i32; 2],
    look: i32,
    pad: i32,
    pending: i32,
    upscaling: i32,
    failed: u32,
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_live() -> Live {
    let s = prefs::settings();
    Live {
        scene: s.scene,
        applied: s.applied,
        look: s.look,
        pad: s.pad,
        pending: s.volume.is_some().into(),
        upscaling: s.upscaling.map_or(0, |e| e as i32),
        failed: prefs::unrecovered(),
    }
}
#[repr(C)]
struct Display {
    title: [u8; 128],
    values: [[u8; 40]; 13],
    hints: [[u8; 80]; 13],
    labels: u32,
    rows: i32,
    inactive: u32,
    width: i32,
    height: i32,
}
fn copied<const N: usize>(bytes: &[u8]) -> [u8; N] {
    assert!(bytes.len() < N);
    let mut dst = [0; N];
    dst[..bytes.len()].copy_from_slice(bytes);
    dst
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_display(o: Options) -> Display {
    let d = display::page(o, false);
    let Page::Display(v) = d.page else {
        unreachable!()
    };
    Display {
        title: copied(value(&display::measure())),
        values: core::array::from_fn(|i| copied(d.value(i as i32).unwrap_or_default())),
        hints: core::array::from_fn(|i| copied(d.hint(i as i32))),
        labels: d
            .labels
            .iter()
            .enumerate()
            .fold(0, |bits, (i, name)| bits | ((!name.is_empty() as u32) << i)),
        rows: d.rows,
        inactive: d.inactive,
        width: v.width,
        height: v.height,
    }
}
