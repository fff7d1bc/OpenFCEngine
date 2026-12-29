//! Prepare a mesh for packet generation. A rigid object moves its light
//! into local space once. A rig moves each part's vertices and normals
//! into camera space, using the same joint samples as the player mounts.
use super::projection::{self, Clip, Frustum};
use crate::{
    camera::View,
    catalogue::models::{
        ARTICULATED, FEATURES, MATRIX_CAPACITY, NORMALS as NORMAL_FRAMES, POINT_CAPACITY, VERTICES,
    },
    contacts::{BASIS, Shape, basis, packed, store_vector, vector},
    geometry::{Pose, Vec3, rotate},
    mission::level::{MODEL_CLIP, MODEL_POINTS, UV_SHIFT},
    records::Records,
};
use core::ops::Range;

mod parts;
#[cfg(test)]
mod tests;

pub const VERTEX_BASE: u32 = 0x4a05b0;
pub const NORMALS: u32 = 0x4a05b4;
pub const TRANSFORMS: u32 = 0x4a05c0;
pub(crate) const BASE_LIGHT: u32 = 0x4a0740;
pub(crate) const NORMAL_DATA: u32 = 0x4a0758;
pub const LIGHT: u32 = 0x4a0f60;
pub(crate) const MATRIX_BYTES: u32 = 48;
const ORIGIN: u32 = 36;
const POINT_BYTES: u32 = 8;
const _: () = {
    assert!(TRANSFORMS + MATRIX_CAPACITY * MATRIX_BYTES == BASE_LIGHT);
    assert!(NORMAL_DATA + POINT_CAPACITY * POINT_BYTES == MODEL_POINTS);
};

pub trait Display {
    fn horizontal(&self, r: Records<'_>, side: i32) -> i32;
    fn project(&self, r: Records<'_>, points: u32, masks: u32, count: u32);
}

pub fn set_uv(r: Records<'_>, u: u32, v: u32) {
    r.set_u16(UV_SHIFT, (u | (v << 8)) as u16);
}

fn load(r: Records<'_>, key: u32) -> Pose {
    Pose {
        basis: basis(r, key),
        origin: vector(r, key + ORIGIN),
    }
}

/// The camera-relative translation is temporary. Keep the saved origin
/// separate from the live columns. A caller can write over the next input
/// column or even the camera selector while this transform is in progress.
pub fn view(r: Records<'_>, pose: u32, mut output: impl FnMut(u32, Vec3)) {
    let saved = vector(r, pose + ORIGIN);
    for i in 0..3 {
        let at = pose + ORIGIN + 4 * i;
        let eye = View::eye_component(r, i);
        r.set_u32(at, r.u32(at).wrapping_sub(eye));
    }
    let camera = View::rotation(r);
    for i in 0..4 {
        output(i, rotate(&camera, vector(r, pose + 12 * i)));
    }
    store_vector(r, pose + ORIGIN, saved);
}

fn light_row(axis: Vec3, light: Vec3) -> i32 {
    // Drop the low two bits before multiplying, sum in 32 bits and
    // shift only once. Rounding each term separately darkens the mesh.
    axis.into_iter().zip(light).fold(0i32, |sum, (a, b)| {
        sum.wrapping_add((a >> 2).wrapping_mul(b >> 2))
    }) >> 12
}

pub(super) fn frame_data(r: Records<'_>, table: u32, frame: i32) -> u32 {
    let frames = r.u32(table);
    r.u32((frames + 4).wrapping_add_signed(4 * frame))
}

fn transform(r: Records<'_>, pose: Pose, source: u32, dest: u32, range: Range<u32>) {
    for index in range {
        let offset = index * POINT_BYTES;
        let point = pose.packed_point(packed(r, source + offset));
        for (axis, value) in point.into_iter().enumerate() {
            r.set_u16(dest + offset + 2 * axis as u32, value as u16);
        }
        // The last halfword belongs to the caller.
    }
}

fn rigid(r: Records<'_>, display: &impl Display, model: u32, frame: i32) {
    let points = r.u32(MODEL_POINTS);
    let masks = r.u32(MODEL_CLIP);
    let light = vector(r, BASE_LIGHT);
    for i in 0..3 {
        let axis = vector(r, TRANSFORMS + 12 * i);
        r.set_u32(LIGHT + 4 * i, light_row(axis, light) as u32);
    }
    r.set_u32(NORMALS, frame_data(r, model + NORMAL_FRAMES, frame) + 4);
    let block = frame_data(r, model + VERTICES, frame);
    let count = r.u32(block);
    r.set_u32(VERTEX_BASE, block + 4);
    transform(r, load(r, TRANSFORMS), block + 4, points, 0..count);
    display.project(r, points, masks, count);
}

pub fn prepare(
    r: Records<'_>,
    display: &impl Display,
    shape: Shape,
    hidden: impl FnOnce() -> bool,
) -> bool {
    let model = r.u32(shape.key());
    if model == 0 || hidden() {
        return false;
    }
    let frame = if r.u32(model + FEATURES) & ARTICULATED != 0 {
        0
    } else {
        shape.frame(r)
    };
    view(r, shape.key() + BASIS, |i, column| {
        store_vector(r, TRANSFORMS + 12 * i, column)
    });
    // Bounds follow the live instance after composition. The original
    // model still supplies the mesh if the sphere is visible.
    let first = (shape.box_table(r) + 8).wrapping_add_signed(frame * 16);
    let center = load(r, TRANSFORMS).packed_point(packed(r, first));
    if projection::clip(
        r,
        center,
        shape.volume_radius(r),
        Frustum::PackedVolume,
        |side| display.horizontal(r, side),
    ) != Clip::Inside
    {
        return false;
    }
    if r.u32(model + FEATURES) & ARTICULATED != 0 {
        parts::articulate(r, display, shape, model, None);
    } else {
        rigid(r, display, model, frame);
    }
    true
}

pub(super) fn camera(r: Records<'_>, shape: Shape) -> Pose {
    let mut camera = Pose::default();
    view(r, shape.key() + BASIS, |i, column| {
        if i == 3 {
            camera.origin = column;
        } else {
            camera.basis[i as usize] = column;
        }
    });
    camera
}

pub fn pieces(r: Records<'_>, display: &impl Display, shape: Shape, motion: u32) {
    let model = r.u32(shape.key());
    let camera = camera(r, shape);
    parts::articulate(r, display, shape, model, Some((camera, motion)));
}
