//! The world-tick fixture supplies scene observers. The real publication
//! order, map motion, blink masks and notification timers run between them.
use crate::{
    catalogue_ffi::with_records,
    geometry::Basis,
    records::Records,
    render_ffi::Display,
    tactical::{fade, scene::Scene},
};
unsafe extern "C" {
    fn trap_select_camera(slot: u32);
    fn fc_transform_lamp();
    fn fc_prepare_view(slot: u32, actor: u32, basis: *mut Basis);
    fn trap_prepare_contacts();
    fn fc_draw_view(slot: u32, actor: u32, basis: *const Basis);
    fn fc_draw_radar(actor: u32, position: u32, direction: u32);
    fn fc_draw_tactical(actor: u32, center: u32);
    fn fc_draw_panel(ink: u32, x: u32, y: u32, w: u32, h: u32, trans: i32);
    fn fc_draw_hud(actor: u32);
    fn fc_tick_fade(slot: u32, full: i32);
    fn fc_monotonic_us() -> u64;
    fn fc_draw_text(key: *const u8, x: i32, y: i32, ink: u16);
    fn fc_draw_radio(slot: u32);
    fn fc_update_radio(draw: i32);
    fn fc_submit_view(slot: u32);
}

// SAFETY: the fixture borrows matrices and label bytes only during the call.
impl Scene for Display {
    fn select(&self, _: Records<'_>, camera: u32) {
        unsafe { trap_select_camera(camera) }
    }
    fn lamp(&self, _: Records<'_>) {
        unsafe { fc_transform_lamp() }
    }
    fn prepare(&self, _: Records<'_>, slot: u32, actor: u32) -> Basis {
        let mut scaled = [[0; 3]; 3];
        unsafe { fc_prepare_view(slot, actor, &mut scaled) };
        scaled
    }
    fn contacts(&self, _: Records<'_>) {
        unsafe { trap_prepare_contacts() }
    }
    fn draw(&self, _: Records<'_>, slot: u32, actor: u32, basis: &Basis) {
        unsafe { fc_draw_view(slot, actor, basis) }
    }
    fn map(&self) {}
    fn radar(&self, _: Records<'_>, actor: u32, position: u32, direction: u32) {
        unsafe { fc_draw_radar(actor, position, direction) }
    }
    fn tactical(&self, _: Records<'_>, actor: u32, center: u32) {
        unsafe { fc_draw_tactical(actor, center) }
    }
    fn divider(&self, _: Records<'_>) {
        unsafe { fc_draw_panel(1, 318, 0, 2, 480, 0) }
    }
    fn hud(&self, _: Records<'_>, actor: u32) {
        unsafe { fc_draw_hud(actor) }
    }
    fn fade(&self, _: Records<'_>, slot: u32, full: bool) {
        unsafe { fc_tick_fade(slot, full.into()) }
    }
    fn milliseconds(&self) -> u32 {
        unsafe { (fc_monotonic_us() / 1000) as u32 }
    }
    fn notice(&self, r: Records<'_>, key: u32, x: i32, ink: u16) {
        unsafe { fc_draw_text(r.host_buffer(key, 1), x, 120, ink) }
    }
    fn radio(&self, _: Records<'_>, slot: u32) {
        unsafe { fc_draw_radio(slot) }
    }
    fn update_radio(&self, _: Records<'_>) {
        unsafe { fc_update_radio(1) }
    }
    fn submit(&self, _: Records<'_>, slot: u32) {
        unsafe { fc_submit_view(slot) }
    }
}
#[unsafe(no_mangle)]
extern "C" fn fc_view_fade(slot: u32, full: i32) {
    with_records(|r| fade::draw(r, slot, full != 0, || false));
}
#[unsafe(no_mangle)]
extern "C" fn real_trigger_exit(actor: u32) {
    let cue = with_records(|r| fade::trigger(r, actor));
    if cue {
        crate::sound::point(24, 0, 0);
    }
}
