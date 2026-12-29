//! A viewport fixes its eye once. A model or a depth observer can
//! publish effects for a later pass, so sample each list just in time.
use super::{
    Light, Lighting, bolts, camera, in_range, project_local, pulses, ribbons, rings, strands,
};
use crate::{
    actors::{Actor, center, class},
    contacts::{DRAW_FLAGS, ORIGIN, packed, vector},
    effects::{
        ATTACHMENT, Bucket, DEFER, FLAGS, POLICY, POLICY_HIGH, POSE, WIDTH, links,
        particles::{RED, cloud},
        pose,
    },
    fragments::fragments,
    geometry::{Pose, Vec3},
    records::Records,
    render::{
        glow::Glow,
        packet::{BLEND, COMMAND, CURSOR, Packet},
        projection::{self, Clip, Frustum},
    },
};

pub trait Scene: Lighting {
    fn center(&self, r: Records<'_>, slot: u32) -> Vec3;
    fn shifts(&self, r: Records<'_>, uv: [u8; 2]);
    fn model(&self, r: Records<'_>, model: u32, attributes: &mut u32, groups: u8);
    fn shadow(&self, r: Records<'_>, model: u32);
    fn cloud(&self, r: Records<'_>, owner: u32, cell: u32, point: [i16; 3], flag: u8);
    fn glow(&self, r: Records<'_>, owner: u32, point: [i16; 3]) -> u32;
    fn flash_depth(&self, r: Records<'_>, first: u32, end: u32, owner: u32, depth: i16);
    fn fragment_depth(
        &self,
        r: Records<'_>,
        first: u32,
        link: u32,
        points: &[[i16; 3]; 5],
        corners: u32,
    );
}

fn models(r: Records<'_>, scene: &impl Scene, eye: Vec3) {
    let mut attributes = 0;
    let mut link = r.u32(links::ATTACHMENTS);
    while link != 0 {
        let model = r.u32(link + links::SOURCE);
        if model != 0
            && r.u8(link + links::FLAGS) & links::OWNS_MODEL != 0
            && in_range(vector(r, model + ORIGIN), eye, r.u32(model + 64) as i32)
        {
            if let Some(uv) = links::shifts(r, link) {
                scene.shifts(r, uv);
            }
            scene.model(r, model, &mut attributes, r.u8(link + links::GROUPS));
            // Drawing can replace both the override and its source.
            if links::shifts(r, link).is_some() {
                scene.shifts(r, [0; 2]);
            }
            let live = r.u32(link + links::SOURCE);
            if r.u8(live + DRAW_FLAGS) & 16 != 0 {
                scene.shadow(r, live);
            }
        }
        link = r.u32(link);
    }
}

pub(crate) fn cell_size(r: Records<'_>, key: u32) -> u8 {
    (r.u16(key + cloud::AGE_SIZE) >> 13).max(1) as u8
}

pub(crate) fn cell_blend(r: Records<'_>, owner: u32) -> u8 {
    let mode = r.u8(owner + cloud::DRAW);
    if mode & 16 != 0 {
        2
    } else if mode & 32 != 0 {
        3
    } else {
        1
    }
}

fn cell(r: Records<'_>, scene: &impl Scene, owner: u32, key: u32, flag: u8, view: &Pose) {
    let mut point = project_local(view, packed(r, key + cloud::POINT));
    scene.point(r, &mut point);
    let [x, y, z] = point;
    // Stock cells keep the full width even in split view. Only a
    // horizontal miss can be recovered in the extra display margin.
    if x as u16 >= 2560 {
        scene.cloud(r, owner, key, point, flag);
        return;
    }
    if y as u16 >= 1920 || z <= 256 {
        return;
    }
    let size = i32::from(cell_size(r, key));
    let packet = Packet::allocate(r);
    let blend = cell_blend(r, owner);
    r.set_u8(packet.0 + BLEND, blend);
    r.set_u8(packet.0 + COMMAND, flag | 0x35);
    packet.set_xy(r, 1, [size; 2]);
    for i in 0..3 {
        r.set_u8(packet.colour(0) + 1 + i, r.u8(key + RED + i));
    }
    packet.set_xy(r, 0, [i32::from(x / 4), i32::from(y / 4)]);
    r.set_u32(packet.0, z as u32 - 256);
}

fn cloud(r: Records<'_>, scene: &impl Scene, owner: u32, eye: Vec3) {
    let flag = r.u8(owner + cloud::DRAW) & 8;
    let mut key = r.u32(owner + cloud::ACTIVE);
    let axes = (r.u8(owner + POLICY_HIGH) & 1 != 0).then(|| pose::source_pose(r, owner));
    let origin = vector(r, axes.map_or(owner + 40, |p| p + 36));
    if in_range(origin, eye, 0) {
        let view = camera(r, origin, axes);
        while key != 0 {
            cell(r, scene, owner, key, flag, &view);
            key = r.u32(key);
        }
    }
}

fn light(r: Records<'_>, scene: &impl Scene, owner: u32, pose: u32, first: u32, kind: Light) {
    let radius = i32::from(r.u16(owner + WIDTH) as i16) << 4;
    let link = r.u32(owner + ATTACHMENT);
    let shell = link != 0
        && r.u8(link + links::KIND) == 0
        && Actor::at(r.u32(link + 4)).is_some_and(|actor| actor.class(r) == class::SPLIT);
    let packet = Packet(first);
    let core = r.u32(packet.colour(0));
    let colour = if shell && core >> 8 == 0 {
        r.u32(packet.colour(1))
    } else {
        core
    };
    scene.emit(kind, vector(r, pose + 36), radius, colour);
}

pub(crate) fn light_shape(r: Records<'_>, owner: u32, width: i32) -> Glow {
    let mode = r.u16(owner + 140) & 6;
    let phase = if mode == 0 {
        0
    } else {
        ((r.u16(owner + 144) as i16 as u32) << 8) | u32::from(r.u8(owner + 143))
    };
    Glow {
        star: mode == 4,
        primary: r.u32(owner + 120),
        secondary: r.u32(owner + 124),
        cap: r.u8(owner + 142).into(),
        size: width as u32,
        bias: 512,
        phase,
    }
}

fn glow(r: Records<'_>, scene: &impl Scene, owner: u32, eye: Vec3) {
    let link = r.u32(owner + ATTACHMENT);
    let model = if link == 0 {
        0
    } else {
        r.u32(link + links::SOURCE)
    };
    let anchor = pose::anchor(
        r,
        model,
        r.u16(owner + POLICY).into(),
        false,
        link,
        owner + POSE,
    );
    let width = i32::from(r.u16(owner + WIDTH) as i16);
    let radius = width << 4;
    let origin = vector(r, anchor + 36);
    if !in_range(origin, eye, radius) {
        return;
    }
    let mut point = camera(r, origin, None).origin.map(|v| (v >> 4) as i16);
    match projection::clip(
        r,
        point.map(i32::from),
        radius,
        Frustum::PackedCenter,
        |x| x,
    ) {
        Clip::Near => return,
        Clip::Outside => {
            let first = scene.glow(r, owner, point);
            if first != 0 {
                light(r, scene, owner, anchor, first, Light::WideGlow);
            }
            return;
        }
        Clip::Inside => {}
    }
    scene.point(r, &mut point);
    let glow = light_shape(r, owner, width);
    let first = r.u32(CURSOR);
    glow.draw(r, point);
    let end = r.u32(CURSOR);
    if !glow.star && end > first {
        scene.flash_depth(r, first, end, owner, point[2]);
        light(r, scene, owner, anchor, first, Light::Glow);
    }
}

pub fn frame(r: Records<'_>, scene: &impl Scene, slot: u32) {
    let eye = match r.u32(center::CURRENT) {
        0 => scene.center(r, slot),
        guide => vector(r, guide + 80),
    };
    strands(r, scene, eye);
    bolts(r, scene, eye);
    pulses(r, scene);
    models(r, scene, eye);
    fragments(r, scene, Bucket::Pieces.first(r), eye);
    rings(r, scene, Bucket::Ring.first(r), eye);
    let mut owner = Bucket::Cloud.first(r);
    while owner != 0 {
        if r.u8(owner + FLAGS) & DEFER == 0 {
            cloud(r, scene, owner, eye);
        }
        owner = r.u32(owner);
    }
    owner = Bucket::Glow.first(r);
    while owner != 0 {
        if r.u8(owner + FLAGS) & DEFER == 0 {
            glow(r, scene, owner, eye);
        }
        owner = r.u32(owner);
    }
    ribbons(r, scene, Bucket::Ribbon.first(r), eye);
}

#[cfg(test)]
mod tests;
