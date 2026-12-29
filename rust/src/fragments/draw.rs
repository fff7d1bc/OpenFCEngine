//! Loose faces carry a single packed normal. It stays in the fifth
//! slot for both triangles and quads while the corners are projected.
use super::*;
use crate::{
    effects::{links, pose},
    render::{
        effects::{Scene, camera, in_range, project_local},
        material,
        packet::CURSOR,
    },
};

fn face(r: Records<'_>, scene: &impl Scene, owner: u32, part: u32) {
    let count = usize::from(r.u8(part + KIND) & !ATTACHED);
    if !matches!(count, 3 | 4) {
        return;
    }
    let angle = |field| i32::from(r.u16(part + field) as i16);
    let local = world_axes(r, angle(PITCH), angle(YAW), 0);
    let mut view = camera(r, vector(r, position(r, part)), None);
    view.basis = local.map(|axis| rotate(&view.basis, axis));
    let mut points = [[0; 3]; 5];
    let mut masks = [0; 4];
    for (i, p) in points[..count].iter_mut().enumerate() {
        *p = project_local(&view, packed(r, part + 8 * i as u32));
    }
    scene.points(r, &mut points[..count], &mut masks[..count]);
    if masks.into_iter().fold(0, |all, mask| all | mask) != 0xc0 {
        return;
    }
    points[4] = packed(r, part + faces::NORMAL).map(|v| v as i16);
    let entry = r
        .u32(owner + MODEL_STATE)
        .wrapping_add(r.u16(part + faces::MATERIAL).into());
    let first = r.u32(CURSOR);
    if material::fragment(r, count as u32, r.u8(part + faces::STYLE), entry, &points) {
        scene.fragment_depth(r, first, r.u32(owner + ATTACHMENT), &points, count as u32);
    }
}

fn loose(r: Records<'_>, scene: &impl Scene, owner: u32, eye: Vec3) {
    if r.u8(owner + FLAGS) & DEFER != 0
        || r.u8(owner + PIECE_FLAGS) & (WHOLE | BREAKUP) != 0
        || !in_range(vector(r, pose::source_pose(r, owner) + 36), eye, 0)
    {
        return;
    }
    let mut part = r.u32(owner + HEAD);
    let shifts = || links::shifts(r, r.u32(owner + ATTACHMENT));
    if let Some(uv) = shifts() {
        scene.shifts(r, uv);
    }
    while part != 0 {
        face(r, scene, owner, part);
        part = r.u32(part + NEXT);
    }
    // A material can have replaced the live link during submission.
    if shifts().is_some() {
        scene.shifts(r, [0; 2]);
    }
}

pub(crate) fn fragments(r: Records<'_>, scene: &impl Scene, mut first: u32, eye: Vec3) {
    while first != 0 {
        loose(r, scene, first, eye);
        first = r.u32(first);
    }
}
