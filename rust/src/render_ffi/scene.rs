//! Both views render on the mission thread. During the contact pass the
//! prepared matrices are owned by Rust and the field tables by the visit.
use super::effects::Display;
use crate::{
    actors::props,
    actors_ffi::{self, Host},
    camera::View,
    geometry::Basis,
    hud,
    records::Records,
    render::effects,
    sprites::draw,
    tactical::{
        fade,
        scene::{self, Scene},
    },
};

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_session_map(active: i32);
    fn fc_monotonic_us() -> u64;
}

// SAFETY for value-only services: the display, observer and packet queue
// belong to this thread and the run loop does not submit recursively.
impl Scene for Display {
    fn select(&self, r: Records<'_>, camera: u32) {
        View::select(r, camera);
    }
    fn lamp(&self, r: Records<'_>) {
        scene::camera::lamp(r);
    }
    fn prepare(&self, r: Records<'_>, slot: u32, actor: u32) -> Basis {
        self.select(r, scene::camera_id(r, actor));
        scene::camera::prepare(r, slot, actor, |z, x, table| {
            let mut scaled = [[0; 3]; 3];
            crate::render::terrain::prepare_original(r, z, x, table, |basis| scaled = basis);
            scaled
        })
    }
    fn contacts(&self, r: Records<'_>) {
        crate::lifecycle::world_update();
        actors_ffi::prepare_contacts(r);
    }
    fn draw(&self, r: Records<'_>, slot: u32, actor: u32, basis: &Basis) {
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_session_map(0)
        }
        #[cfg(not(feature = "module-tests"))]
        crate::session_ffi::map(false);
        self.select(r, scene::camera_id(r, actor));
        let [z, x] = scene::camera::origin(r, slot);
        let table = scene::camera::table(slot);
        super::wide::terrain(r, z, x, table, *basis);
        draw::visible(r, self, z, x, table);
        props::visit(r, &Host, z, x, table);
        actors_ffi::drawing::view(r, slot);
        effects::frame(r, self, slot);
        super::wide::world_end(r);
    }
    fn map(&self) {
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_session_map(1)
        }
        #[cfg(not(feature = "module-tests"))]
        crate::session_ffi::map(true)
    }
    fn radar(&self, r: Records<'_>, actor: u32, position: u32, direction: u32) {
        hud::radar::draw(r, actor, position, direction);
    }
    fn tactical(&self, r: Records<'_>, actor: u32, center: u32) {
        hud::tactical::draw(r, self, actor, center);
    }
    fn divider(&self, r: Records<'_>) {
        hud::panel(r, 1, [318, 0], [2, 480], false);
    }
    fn hud(&self, r: Records<'_>, actor: u32) {
        hud::draw(r, self, actor);
    }
    fn fade(&self, r: Records<'_>, slot: u32, full: bool) {
        fade::draw(r, slot, full, || {
            crate::frontend_ffi::appearance() & crate::profile::settings::FLASH != 0
        });
    }
    fn milliseconds(&self) -> u32 {
        unsafe { (fc_monotonic_us() / 1000) as u32 }
    }
    fn notice(&self, r: Records<'_>, key: u32, x: i32, ink: u16) {
        hud::font::Label::Record(key).draw(r, [x, 120], ink);
    }
    fn radio(&self, r: Records<'_>, slot: u32) {
        hud::radio::draw(r, self, slot);
    }
    fn update_radio(&self, r: Records<'_>) {
        hud::radio::update(r, self, true);
    }
    fn submit(&self, r: Records<'_>, slot: u32) {
        crate::render::software::submit::view(r, &super::software::Surface, slot);
    }
}
