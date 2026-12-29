//! Particle velocities and positions are packed in signed halfwords.
//! Glows consume the primary random stream. Clouds keep a separate
//! secondary stream, including discarded scatter and jitter draws.
use super::{ATTACHMENT, DEFER, FLAGS, METHOD, POLICY, POSE, Storage, WIDTH, World, pose};
use crate::{
    contacts::{basis, packed},
    geometry::{Vec3, model_vector, world_axes},
    pool::Route,
    random,
    records::Records,
};

pub(crate) mod cloud;
mod glow;
pub use glow::update as update_glows;
#[cfg(test)]
mod tests;
mod tint;
pub(crate) use tint::RED;

pub trait Emitter: Storage {
    fn crowded(&self) -> bool;
    fn primary(&self) -> u32 {
        random::primary()
    }
    fn secondary(&self) -> u32 {
        random::secondary()
    }
}

fn half(r: Records<'_>, key: u32) -> i32 {
    i32::from(r.u16(key) as i16)
}

fn component(axis: i32, scale: i32) -> u16 {
    ((axis >> 4).wrapping_mul(scale) >> 12) as u16
}

fn transform(r: Records<'_>, pose: u32, field: u32) {
    let v = model_vector(&basis(r, pose), packed(r, field));
    for (i, c) in v.into_iter().enumerate() {
        r.set_u16(field + 2 * i as u32, c as u16);
    }
}

fn anchor(r: Records<'_>, owner: u32, rotate: bool) -> u32 {
    let link = r.u32(owner + ATTACHMENT);
    let source = if link == 0 { 0 } else { r.u32(link + 52) };
    pose::anchor(
        r,
        source,
        r.u16(owner + POLICY).into(),
        rotate,
        link,
        owner + POSE,
    )
}

fn visit(r: Records<'_>, mut owner: u32, mut update: impl FnMut(u32)) {
    while owner != 0 {
        if r.u8(owner + FLAGS) & DEFER == 0 {
            update(owner);
        }
        owner = r.u32(owner);
    }
}
