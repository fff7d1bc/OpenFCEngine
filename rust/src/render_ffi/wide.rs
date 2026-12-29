//! One camera at a time borrows the arena. Only the auxiliary-pass
//! indicator is queried synchronously by the shadow and trace observers.
//! Keep it separate so a nested observer never borrows the camera.
use crate::{
    exclusive::State,
    geometry::Basis,
    records::{Records, enter},
    render::wide::{self, Camera, Display},
};
use core::sync::atomic::{AtomicU32, Ordering};
#[cfg(feature = "module-tests")]
mod module_tests;
#[cfg(not(feature = "module-tests"))]
use crate::{contacts::Shape, render::wide::Attributes};

static CAMERA: State<Camera> = State::new(Camera::new());
static ACTIVE: AtomicU32 = AtomicU32::new(0);

pub(crate) fn with<R>(f: impl FnOnce(&mut Camera) -> R) -> R {
    CAMERA.try_with(f).expect("nested camera draw")
}
pub(crate) fn running() -> bool {
    ACTIVE.load(Ordering::Relaxed) != 0
}

#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_scene_wide() -> i32;
    fn fc_scene_capturing() -> i32;
}

struct Host;
impl Display for Host {
    fn allocate(&self, size: u32) -> bool {
        crate::records::storage::draw(size)
    }
    fn clear(&self) {
        crate::records::storage::clear_draw()
    }
    fn margin(&self) -> i32 {
        // SAFETY: read the live viewport on the rendering thread.
        #[cfg(feature = "module-tests")]
        return unsafe { fc_scene_wide() };
        #[cfg(not(feature = "module-tests"))]
        super::presentation::wide()
    }
    fn capturing(&self) -> bool {
        // SAFETY: read the capture policy for this frame.
        #[cfg(feature = "module-tests")]
        return unsafe { fc_scene_capturing() != 0 };
        #[cfg(not(feature = "module-tests"))]
        super::presentation::capturing()
    }
    fn begin(&self, margin: u32) {
        ACTIVE.store(margin, Ordering::Relaxed);
    }
    fn finish(&self) -> bool {
        ACTIVE.store(0, Ordering::Relaxed);
        #[cfg(feature = "module-tests")]
        return module_tests::accepted();
        #[cfg(not(feature = "module-tests"))]
        true
    }
    fn terrain(
        &self,
        r: Records<'_>,
        z: u32,
        x: u32,
        table: u32,
        basis: &Basis,
        margin: u32,
    ) -> bool {
        let complete = super::terrain::draw(r, z, x, table, basis, margin);
        // A test observer can refuse a fan while the section is being
        // drawn. Stop before any later window or decal observes the arena.
        #[cfg(feature = "module-tests")]
        if module_tests::failed() {
            return false;
        }
        complete
    }
    fn decals(&self, r: Records<'_>, z: u32, x: u32, mask: u32, margin: u32) {
        #[cfg(feature = "module-tests")]
        module_tests::decals(r, z, x, mask, margin);
        #[cfg(not(feature = "module-tests"))]
        crate::sprites::draw::margin(r, &super::effects::Display, z, x, mask, margin);
    }
    fn project(
        &self,
        r: Records<'_>,
        points: u32,
        masks: u32,
        count: u32,
        margin: u32,
        capture: Option<super::Capture<'_>>,
    ) {
        super::project_mesh(r, points, masks, count, margin, capture)
    }
}

#[cfg(not(feature = "module-tests"))]
pub(crate) fn model(r: Records<'_>, shape: Shape, attributes: Attributes, groups: u32) -> bool {
    with(|camera| camera.model(r, &Host, shape, attributes, groups))
}

#[cfg(not(feature = "module-tests"))]
pub(super) fn cloud(r: Records<'_>, owner: u32, cell: u32, point: [i16; 3], flag: u8) {
    with(|camera| camera.cloud(r, owner, cell, point, flag));
}
#[cfg(not(feature = "module-tests"))]
pub(super) fn glow(r: Records<'_>, owner: u32, point: [i16; 3]) -> u32 {
    with(|camera| camera.glow(r, &Host, owner, point))
}
#[cfg(not(feature = "module-tests"))]
pub(super) fn fragment(first: u32, link: u32, points: &[[i16; 3]; 5], corners: u32) {
    let depths = points.map(|p| p[2]);
    with(|camera| camera.fragment(first, link, &depths[..corners as usize]));
}
#[cfg(not(feature = "module-tests"))]
pub(super) fn flash(r: Records<'_>, first: u32, end: u32, owner: u32, depth: i16) {
    with(|camera| camera.flash(r, first, end, owner, depth.into()));
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_wide_running"))]
#[cfg(feature = "module-tests")]
extern "C" fn fc_wide_running() -> i32 {
    running().into()
}

pub(super) fn terrain(r: Records<'_>, z: u32, x: u32, table: u32, basis: Basis) {
    with(|camera| camera.terrain(r, &Host, z, x, table, basis));
}
pub(crate) fn margins(r: Records<'_>, slot: u32) {
    with(|camera| camera.margins(r, &Host, slot));
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn real_wide_world_end() {
    // SAFETY: the camera fixture still owns the live world packets.
    unsafe { enter(world_end) }
}
pub(super) fn world_end(r: Records<'_>) {
    with(|camera| camera.world_end(r));
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn real_wide_terrain(z: u32, x: u32, table: u32, basis: *const Basis) {
    // SAFETY: the fixture owns its table and a complete nine-word basis.
    unsafe { enter(|r| terrain(r, z, x, table, basis.read_unaligned())) }
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_wide_hud_next"))]
pub(super) extern "C" fn hud_next(side: i32) {
    if running() {
        return;
    }
    // SAFETY: the renderer is between two synchronous HUD producers.
    unsafe { enter(|r| with(|camera| camera.hud_next(r, side))) }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_wide_hud_side(packet: u32) -> i32 {
    with(|camera| camera.hud_side(packet))
}
pub(super) fn capture(r: Records<'_>, full: bool) {
    if !running() {
        with(|camera| camera.capture(r, wide::policy(r, Host.margin()) != 0, full))
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_wide_capture(full_width: i32) {
    // SAFETY: the camera fixture still owns the original depth list.
    unsafe { enter(|r| capture(r, full_width != 0)) }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_wide_head(original: u32) -> u32 {
    // SAFETY: the active viewport still owns the frame being presented.
    unsafe {
        enter(|r| {
            if wide::policy(r, Host.margin()) == 0 {
                return original;
            }
            with(|camera| camera.head().unwrap_or(original))
        })
    }
}
#[cfg(not(feature = "module-tests"))]
pub(super) fn capturing() -> bool {
    Host.capturing()
}

pub(crate) fn address(r: Records<'_>, original: u32) -> u32 {
    if original == 0 || wide::policy(r, Host.margin()) == 0 {
        return original;
    }
    with(|camera| camera.address(original))
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_wide_address")]
extern "C" fn fc_wide_address(original: u32) -> u32 {
    // SAFETY: the view is still live during decoding.
    unsafe { enter(|r| address(r, original)) }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_wide_close() {
    with(|camera| camera.close(&Host));
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_copy_occluders(expanded: i32, out: *mut wide::Occluders) {
    with(|camera| {
        // SAFETY: the fixture supplies storage for one complete list.
        unsafe {
            core::ptr::copy_nonoverlapping(camera.occluders(expanded != 0), out, 1);
        }
    });
}
