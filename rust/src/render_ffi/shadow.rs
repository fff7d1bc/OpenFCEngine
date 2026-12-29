//! A support lookup can be omitted for models with ground-only shadows.
use super::Display;
use crate::{
    contacts::{ORIGIN, Shape},
    geometry::Vec3,
    records::Records,
    render::shadow::Shadows,
};

impl Shadows for Display {
    #[cfg(not(feature = "module-tests"))]
    fn floor(&self, r: Records<'_>, model: Shape, support: bool) -> (i32, u32) {
        let position = crate::contacts::vector(r, model.key() + ORIGIN);
        crate::terrain::floor(r, position, false, support).map_or((0, 0), |sample| {
            (
                sample.height,
                sample.support.map_or(0, crate::actors::Actor::key),
            )
        })
    }
    #[cfg(feature = "module-tests")]
    fn floor(&self, r: Records<'_>, model: Shape, support: bool) -> (i32, u32) {
        unsafe extern "C" {
            fn trap_floor_height(
                point: *const Vec3,
                normal: *mut Vec3,
                material: *mut u32,
                owner: *mut u32,
            ) -> i32;
        }
        let mut actor = 0;
        let output = if support {
            &raw mut actor
        } else {
            core::ptr::null_mut()
        };
        // SAFETY: the observer sees the exact three words from the model
        // and writes at most one support key to the caller's stack.
        let ground = unsafe {
            trap_floor_height(
                r.host_buffer(model.key() + ORIGIN, 12).cast(),
                core::ptr::null_mut(),
                core::ptr::null_mut(),
                output,
            )
        };
        (ground, actor)
    }
    #[cfg(not(feature = "module-tests"))]
    fn cast(
        &self,
        r: Records<'_>,
        model: Shape,
        points: &[Vec3; 5],
        _: i32,
        support: u32,
        strength: u32,
    ) {
        if !super::wide::running() {
            super::overlay::observe(|frame| {
                frame.casters.cast(r, model, points, support, strength)
            });
        }
    }
    #[cfg(feature = "module-tests")]
    fn cast(
        &self,
        _: Records<'_>,
        model: Shape,
        points: &[Vec3; 5],
        ground: i32,
        support: u32,
        strength: u32,
    ) {
        unsafe extern "C" {
            fn fc_shadow_cast(
                model: u32,
                points: *const [Vec3; 5],
                ground: i32,
                support: u32,
                strength: u32,
            );
        }
        // SAFETY: the renderer copies the five three-word points before returning.
        unsafe { fc_shadow_cast(model.key(), points, ground, support, strength) }
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_cast_model_shadow(model: u32) {
    crate::catalogue_ffi::with_records(|r| {
        crate::render::shadow::draw(r, &Display, Shape::at(model))
    });
}
