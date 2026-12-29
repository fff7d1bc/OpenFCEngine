//! Each part inherits the preceding matrix slot. Detached pieces first
//! assemble the hierarchy in model space, then apply their own motion
//! and finally the camera. The ordinary path starts in camera space.
use super::*;
use crate::{
    catalogue::models::{HIERARCHY, POSES},
    contacts::{IDENTITY, store_basis},
    fragments::components,
    geometry::{Joint, Rig, attachment_axes},
};

enum Part {
    Attached(u32),
    Detached(Pose),
}

impl Part {
    fn pose(&self, r: Records<'_>) -> Pose {
        match self {
            Self::Attached(key) => load(r, *key),
            Self::Detached(pose) => *pose,
        }
    }

    fn project(
        &self,
        r: Records<'_>,
        display: &impl Display,
        model: u32,
        joint: Joint,
        points: u32,
        masks: u32,
    ) {
        let normals = joint.normals(r);
        let source = frame_data(r, model + NORMAL_FRAMES, 0) + 4;
        let axes = Pose {
            basis: self.pose(r).basis,
            origin: [0; 3],
        };
        transform(r, axes, source, NORMAL_DATA, normals);

        let range = joint.points(r);
        let count = range.end - range.start;
        let source = frame_data(r, model + VERTICES, 0) + 4;
        transform(r, self.pose(r), source, points, range);

        // A transform may rewrite the clip start. Keep the original count.
        let first = joint.points(r).start;
        display.project(r, points + POINT_BYTES * first, masks + first, count);
    }
}

fn detached(r: Records<'_>, motion: u32, posed: Pose, camera: Pose) -> Pose {
    let angle = |offset| i32::from(r.u16(motion + offset) as i16);
    let local = Pose {
        basis: attachment_axes(r, angle(components::PITCH), angle(components::YAW), 0),
        origin: packed(r, motion).map(|v| v << 4),
    };
    camera.child(local.child(posed))
}

pub(super) fn articulate(
    r: Records<'_>,
    display: &impl Display,
    shape: Shape,
    model: u32,
    mut pieces: Option<(Pose, u32)>,
) {
    let masks = r.u32(MODEL_CLIP);
    if pieces.is_some() {
        for offset in (0..MATRIX_BYTES).step_by(4) {
            r.set_u32(TRANSFORMS + offset, r.u32(IDENTITY + offset));
        }
    }
    let points = r.u32(MODEL_POINTS);
    let vertices = frame_data(r, model + VERTICES, 0);
    let light = vector(r, BASE_LIGHT);
    r.set_u32(VERTEX_BASE, vertices + 4);
    let mut joint = Joint(r.u32(model + HIERARCHY));
    r.set_u32(NORMALS, NORMAL_DATA);
    store_vector(r, LIGHT, light);

    loop {
        let slot = TRANSFORMS + joint.slot(r) * MATRIX_BYTES;
        let local = joint.local(r, r.u32(model + POSES), shape.frame(r), Rig::Model);
        let posed = load(r, slot - MATRIX_BYTES).child(local);
        store_basis(r, slot, posed.basis);
        store_vector(r, slot + ORIGIN, posed.origin);
        let part = match &mut pieces {
            Some((camera, motion)) => {
                let pose = detached(r, *motion, posed, *camera);
                *motion += components::STRIDE;
                Part::Detached(pose)
            }
            None => Part::Attached(slot),
        };
        part.project(r, display, model, joint, points, masks);
        if joint.last(r) {
            break;
        }
        joint.0 += Joint::BYTES;
    }
}
