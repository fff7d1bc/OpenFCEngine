//! Linked fixtures inspect a partially assembled pass or provide
//! a synthetic second window. The desktop publishes only the closed visit.
use super::*;
use crate::{
    catalogue_ffi::with_records,
    contacts::Shape,
    geometry::Vec3,
    mission::phase::{PHASE, PLAY},
    render::{effects::Light, wide::Occluders},
};

unsafe extern "C" {
    fn fc_scene_capturing() -> i32;
    fn fc_wide_running() -> i32;
    fn fc_wide_address(key: u32) -> u32;
    fn fc_wide_occluders(expanded: i32) -> *const Occluders;
}

pub(super) fn address(_: Records<'_>, key: u32) -> u32 {
    // SAFETY: the fixture maps an opaque packet key.
    unsafe { fc_wide_address(key) }
}
pub(super) fn depth(pass: &mut Occlusion, expanded: bool, base: u32, faces: &[Face]) -> bool {
    // SAFETY: one live fixture list per camera. No call mutates it during iteration.
    let models = unsafe { &*fc_wide_occluders(expanded.into()) };
    pass.prepare(base, faces, models.iter())
}

#[unsafe(no_mangle)]
extern "C" fn real_shadow_begin(z: u32, x: u32, table: u32) {
    let expanded = unsafe { fc_wide_running() != 0 };
    let enabled =
        !expanded && unsafe { fc_scene_capturing() != 0 } && with_records(|r| r.u32(PHASE) == PLAY);
    with(|frame| frame.begin(expanded, enabled, z, x, table));
}
#[unsafe(no_mangle)]
extern "C" fn real_shadow_section(samples: u32, points: u32, origin: u32) {
    with(|frame| frame.section(samples, points, origin));
}
#[unsafe(no_mangle)]
extern "C" fn real_shadow_face(packet: u32, a: u32, b: u32, c: u32, d: u32) {
    with_records(|r| with(|frame| frame.face(r, packet, [a, b, c, d], false)))
}
#[unsafe(no_mangle)]
unsafe extern "C" fn real_shadow_cast(
    model: u32,
    points: *const [Vec3; 5],
    _floor: i32,
    support: u32,
    strength: u32,
) {
    // SAFETY: a complete five-point sample is live for this visit.
    if unsafe { fc_wide_running() == 0 } {
        with_records(|r| {
            observe(|frame| {
                frame
                    .casters
                    .cast(r, Shape::at(model), unsafe { &*points }, support, strength)
            })
        })
    }
}
#[repr(C)]
struct Position(Vec3);
#[unsafe(no_mangle)]
extern "C" fn real_light_emit(kind: Light, position: Position, radius: i32, colour: u32) {
    observe(|frame| frame.fire.emit(kind, position.0, radius, colour));
}
#[unsafe(no_mangle)]
extern "C" fn real_light_trail(owner: u32, tip: Position, colour: u32, first: u32) {
    with_records(|r| observe(|frame| frame.fire.trail(r, owner, tip.0, colour, first)))
}
#[unsafe(no_mangle)]
extern "C" fn real_light_sprite(node: u32, row: u32, column: u32) {
    with_records(|r| observe(|frame| frame.fire.sprite(r, node, row, column)))
}

#[unsafe(no_mangle)]
extern "C" fn real_occlusion_prepare(expanded: i32) -> *const Occlusion {
    let expanded = expanded != 0;
    with_records(|r| {
        with(|frame| {
            frame
                .terrain(expanded, |key| address(r, key))
                .map_or(ptr::null(), |(base, faces)| {
                    super::depth(expanded, base, faces)
                })
        })
    })
}

// The fixture owns output storage for every query. A failed query must
// preserve the result of the last successful one.
#[unsafe(no_mangle)]
unsafe extern "C" fn real_terrain_prepare(
    expanded: i32,
    out: *mut TerrainView,
) -> *const TerrainView {
    with_records(|r| {
        with(|frame| {
            let Some((base, faces)) = frame.terrain(expanded != 0, |key| address(r, key)) else {
                return ptr::null();
            };
            unsafe {
                out.write(TerrainView {
                    base,
                    count: faces.len() as u32,
                    faces: faces.as_ptr(),
                })
            };
            out.cast_const()
        })
    })
}
#[unsafe(no_mangle)]
unsafe extern "C" fn real_shadow_prepare(
    expanded: i32,
    tick: u32,
    out: *mut ShadowView,
) -> *const ShadowView {
    with_records(|r| {
        with(|frame| {
            if close(r, frame, expanded != 0, tick, unsafe { &mut *out }) {
                out.cast_const()
            } else {
                ptr::null()
            }
        })
    })
}
#[unsafe(no_mangle)]
unsafe extern "C" fn real_lights_prepare(out: *mut LightPass) -> *const LightPass {
    with_records(|r| {
        with(|frame| {
            if frame.active
                && let Some(pass) = frame.fire.lights(r)
            {
                unsafe { out.write(*pass) };
                out.cast_const()
            } else {
                ptr::null()
            }
        })
    })
}
#[unsafe(no_mangle)]
unsafe extern "C" fn real_fire_prepare(expanded: i32, out: *mut FirePass) -> *const FirePass {
    with_records(|r| {
        with(|frame| {
            if frame.active
                && let Some(pass) = frame.fire.billboards(expanded != 0, |key| address(r, key))
            {
                unsafe { out.write(*pass) };
                out.cast_const()
            } else {
                ptr::null()
            }
        })
    })
}
