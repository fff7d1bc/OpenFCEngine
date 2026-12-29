//! A single viewport submits its effects to the live scene and its depth observers.
#[cfg(feature = "module-tests")]
use crate::records::enter;
use crate::{geometry::Vec3, records::Records, render::effects};
pub(crate) struct Display;
impl effects::Projection for Display {
    fn point(&self, r: Records<'_>, point: &mut [i16; 3]) -> u8 {
        super::project_point(r, point)
    }

    fn points(&self, r: Records<'_>, points: &mut [[i16; 3]], masks: &mut [u8]) {
        super::project(r, points, masks);
    }
    fn mesh(&self, r: Records<'_>, points: u32, masks: u32, count: u32) {
        super::project_records(r, points, masks, count);
    }
}

#[cfg(feature = "module-tests")]
#[repr(C)]
struct Position {
    x: i32,
    y: i32,
    z: i32,
}
#[cfg(feature = "module-tests")]
impl From<Vec3> for Position {
    fn from([x, y, z]: Vec3) -> Self {
        Self { x, y, z }
    }
}

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_scene_wide() -> i32;
    #[cfg(feature = "module-tests")]
    fn fc_light_emit(kind: i32, point: Position, radius: i32, colour: u32);
    #[cfg(feature = "module-tests")]
    fn fc_light_trail(owner: u32, tip: Position, colour: u32, first: u32);
}

#[cfg(not(feature = "module-tests"))]
pub(crate) fn emit(kind: effects::Light, position: Vec3, radius: i32, colour: u32) {
    super::overlay::observe(|frame| frame.fire.emit(kind, position, radius, colour));
}
#[cfg(feature = "module-tests")]
pub(crate) fn emit(kind: effects::Light, position: Vec3, radius: i32, colour: u32) {
    // SAFETY: the scene consumes a copy of the light's position.
    unsafe { fc_light_emit(kind as i32, position.into(), radius, colour) }
}

impl effects::Lighting for Display {
    fn margin(&self) -> i32 {
        // SAFETY: the render thread reads its current display margin.
        #[cfg(feature = "module-tests")]
        return unsafe { fc_scene_wide() };
        #[cfg(not(feature = "module-tests"))]
        super::presentation::wide()
    }
    fn emit(&self, kind: effects::Light, position: Vec3, radius: i32, colour: u32) {
        super::emit(kind, position, radius, colour);
    }
    #[cfg(not(feature = "module-tests"))]
    fn trail(&self, r: Records<'_>, owner: u32, tip: Vec3, colour: u32, first: u32) {
        super::overlay::observe(|frame| frame.fire.trail(r, owner, tip, colour, first));
    }
    #[cfg(feature = "module-tests")]
    fn trail(&self, _: Records<'_>, owner: u32, tip: Vec3, colour: u32, first: u32) {
        // SAFETY: the owner and first packet remain live for this pass.
        unsafe { fc_light_trail(owner, tip.into(), colour, first) }
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_draw_ribbons(first: u32, eye: *const Vec3) {
    // SAFETY: the caller holds three eye components for the whole pass.
    unsafe { enter(|r| effects::ribbons(r, &Display, first, eye.read_unaligned())) }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_draw_strokes(strand: u32, eye: *const Vec3) {
    // SAFETY: the fixture supplies one row list and a fixed eye.
    unsafe { enter(|r| effects::strokes(r, &Display, strand, eye.read_unaligned())) }
}

#[cfg(feature = "module-tests")]
#[repr(C)]
struct Point([i16; 3], u16);

#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_wide_cloud(owner: u32, cell: u32, point: *const Point, flag: u8);
    fn fc_wide_glow(owner: u32, point: *const Point) -> u32;
    fn fc_wide_flash_depth(first: u32, end: u32, owner: u32, depth: i32);
    fn fc_wide_fragment_depth(first: u32, link: u32, points: *const Point, corners: u32);
}

impl effects::Scene for Display {
    #[cfg(not(feature = "module-tests"))]
    fn model(&self, r: Records<'_>, model: u32, attributes: &mut u32, groups: u8) {
        super::wide::model(
            r,
            crate::contacts::Shape::at(model),
            crate::render::wide::Attributes::Local(*attributes),
            groups.into(),
        );
    }
    #[cfg(not(feature = "module-tests"))]
    fn cloud(&self, r: Records<'_>, owner: u32, cell: u32, point: [i16; 3], flag: u8) {
        super::wide::cloud(r, owner, cell, point, flag);
    }
    #[cfg(not(feature = "module-tests"))]
    fn glow(&self, r: Records<'_>, owner: u32, point: [i16; 3]) -> u32 {
        super::wide::glow(r, owner, point)
    }
    #[cfg(not(feature = "module-tests"))]
    fn flash_depth(&self, r: Records<'_>, first: u32, end: u32, owner: u32, depth: i16) {
        super::wide::flash(r, first, end, owner, depth);
    }
    #[cfg(not(feature = "module-tests"))]
    fn fragment_depth(
        &self,
        _: Records<'_>,
        first: u32,
        link: u32,
        points: &[[i16; 3]; 5],
        corners: u32,
    ) {
        super::wide::fragment(first, link, points, corners);
    }

    fn center(&self, r: Records<'_>, slot: u32) -> Vec3 {
        crate::effects_ffi::request::center(r, slot)
    }
    fn shifts(&self, r: Records<'_>, [u, v]: [u8; 2]) {
        super::set_uv(r, u.into(), v.into());
    }
    #[cfg(feature = "module-tests")]
    fn model(&self, _: Records<'_>, model: u32, attributes: &mut u32, groups: u8) {
        // SAFETY: the live local flag word identifies a scenery instance.
        unsafe {
            crate::actors_ffi::fc_wide_model(model, (&raw mut *attributes).cast(), groups.into());
        }
    }
    fn shadow(&self, r: Records<'_>, model: u32) {
        crate::render::shadow::draw(r, self, crate::contacts::Shape::at(model));
    }
    #[cfg(feature = "module-tests")]
    fn cloud(&self, _: Records<'_>, owner: u32, cell: u32, point: [i16; 3], flag: u8) {
        // SAFETY: the display reads one packed point before returning.
        unsafe { fc_wide_cloud(owner, cell, &Point(point, 0), flag) }
    }
    #[cfg(feature = "module-tests")]
    fn glow(&self, _: Records<'_>, owner: u32, point: [i16; 3]) -> u32 {
        // SAFETY: the display reads one packed point before returning.
        unsafe { fc_wide_glow(owner, &Point(point, 0)) }
    }
    #[cfg(feature = "module-tests")]
    fn flash_depth(&self, _: Records<'_>, first: u32, end: u32, owner: u32, depth: i16) {
        // SAFETY: the flash packets are live for this view.
        unsafe { fc_wide_flash_depth(first, end, owner, depth.into()) }
    }
    #[cfg(feature = "module-tests")]
    fn fragment_depth(
        &self,
        _: Records<'_>,
        first: u32,
        link: u32,
        points: &[[i16; 3]; 5],
        corners: u32,
    ) {
        let local = points.map(|xyz| Point(xyz, 0));
        // SAFETY: the observer reads three or four depths synchronously.
        unsafe { fc_wide_fragment_depth(first, link, local.as_ptr(), corners) }
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_draw_effects(slot: u32) {
    // SAFETY: the scene retains all mission pages and its packet arena.
    unsafe { enter(|r| effects::frame(r, &Display, slot)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_draw_fragments(first: u32, eye: *const Vec3) {
    // SAFETY: the fixture supplies three unaligned eye components.
    unsafe { enter(|r| crate::fragments::fragments(r, &Display, first, eye.read_unaligned())) }
}
