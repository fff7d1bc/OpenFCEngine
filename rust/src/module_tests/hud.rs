//! Exercise the real HUD against a small display and stream fixture.
use crate::{
    catalogue_ffi::with_records as run,
    hud::{
        self,
        font::{self, Label},
        radar, radio, tactical,
    },
    render_ffi::{Display, hud::board},
};

#[unsafe(no_mangle)]
extern "C" fn fc_reset_hud() {
    run(font::reset);
}
#[unsafe(no_mangle)]
extern "C" fn fc_register_font(resource: u32) {
    run(|r| font::register(r, resource));
}
#[unsafe(no_mangle)]
extern "C" fn fc_select_hud_font() {
    run(font::select_mode);
}
#[unsafe(no_mangle)]
extern "C" fn fc_check_text_width(key: u32) -> i32 {
    run(|r| Label::Record(key).width(r))
}
#[unsafe(no_mangle)]
extern "C" fn fc_check_draw_text(key: u32, x: i32, y: i32, ink: u16) {
    run(|r| Label::Record(key).draw(r, [x, y], ink));
}
#[unsafe(no_mangle)]
extern "C" fn fc_check_draw_hud(actor: u32) {
    run(|r| hud::draw(r, &Display, actor));
}
#[unsafe(no_mangle)]
extern "C" fn fc_check_update_radio(present: i32) {
    run(|r| radio::update(r, &Display, present != 0));
}
#[unsafe(no_mangle)]
extern "C" fn fc_check_draw_radio(slot: u32) {
    run(|r| radio::draw(r, &Display, slot));
}
#[unsafe(no_mangle)]
extern "C" fn fc_results_board() {
    run(|r| board(r, &mut hud::results::AgreedInput::default()));
}
#[repr(C)]
struct Point {
    z: i32,
    x: i32,
}
#[unsafe(no_mangle)]
extern "C" fn fc_radar_map(z: i32, x: i32) -> Point {
    let [z, x] = run(|r| radar::map(r, [z, x]));
    Point { z, x }
}
#[unsafe(no_mangle)]
extern "C" fn fc_check_draw_radar(actor: u32, position: u32, direction: u32) {
    run(|r| radar::draw(r, actor, position, direction));
}
#[unsafe(no_mangle)]
extern "C" fn fc_check_draw_tactical(actor: u32, center: u32) {
    run(|r| tactical::draw(r, &Display, actor, center));
}
