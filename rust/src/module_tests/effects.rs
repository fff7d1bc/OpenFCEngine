//! Isolated actor fixtures observe requests without constructing a renderer.
use crate::{actors::Actor, records::Records};

unsafe extern "C" {
    fn fc_queue_actor_effect(actor: u32);
    fn fc_start_actor_effect(actor: u32);
    fn fc_set_actor_effect(actor: u32, id: u8, start: i32);
    fn fc_publish_injury_effects(actor: u32, channels: u16);
}

// SAFETY: each fixture observes scalar arguments synchronously.
pub(crate) fn queue(_: Records<'_>, actor: Actor) {
    unsafe { fc_queue_actor_effect(actor.key()) }
}
pub(crate) fn start(_: Records<'_>, actor: Actor) {
    unsafe { fc_start_actor_effect(actor.key()) }
}
pub(crate) fn set(_: Records<'_>, actor: Actor, id: u8, start: bool) {
    unsafe { fc_set_actor_effect(actor.key(), id, start.into()) }
}
pub(crate) fn injury(_: Records<'_>, actor: Actor, channels: u16) {
    unsafe { fc_publish_injury_effects(actor.key(), channels) }
}

use crate::{
    damage::area::{Blast, Pattern},
    geometry::Vec3,
};

unsafe extern "C" {
    fn trap_ring_damage(
        point: *const Vec3,
        power: u32,
        radius: i32,
        inner: u32,
        owner: u32,
        planes: u8,
    );
    fn trap_cone_damage(
        point: *const Vec3,
        power: u32,
        radius: i32,
        inner: u32,
        direction: *const Vec3,
        threshold: i32,
        owner: u32,
    );
    fn fc_release_dome(key: u32);
}

pub(crate) fn release_dome(key: u32) {
    // SAFETY: a fixture either owns this dome or observes its release.
    unsafe { fc_release_dome(key) }
}

pub(crate) fn wave(r: Records<'_>, center: u32, blast: Blast) {
    let point = r.host_word(center).cast();
    let owner = blast.source.map_or(0, Actor::key);
    // SAFETY: the fixture receives the current position words and copies
    // the local direction before starting a nested wave.
    unsafe {
        match blast.pattern {
            Pattern::Ring { inner, planes } => {
                trap_ring_damage(point, blast.power, blast.radius, inner, owner, planes)
            }
            Pattern::Cone {
                inner,
                direction,
                threshold,
            } => trap_cone_damage(
                point,
                blast.power,
                blast.radius,
                inner,
                &direction,
                threshold,
                owner,
            ),
            Pattern::Circle => unreachable!(),
        }
    }
}

use crate::effects::request::Origin;

unsafe extern "C" {
    fn trap_area_damage(point: *const Vec3, power: u32, radius: u32, source: u32);
    fn trap_shake_view(actor: u32, power: u32);
    fn fc_effect_center(player: u32, point: *mut Vec3);
}

pub(crate) fn damage(r: Records<'_>, origin: Origin, power: u16, radius: i16, source: u32) {
    let point = match &origin {
        Origin::Shared(key) => r.host_word(*key).cast(),
        Origin::Local(point) => core::ptr::from_ref(point),
    };
    // SAFETY: the current request keeps both possible sources readable.
    unsafe { trap_area_damage(point, power.into(), radius as u32, source) }
}

pub(crate) fn shake(actor: Actor, power: u32) {
    // SAFETY: the fixture receives only scalar values.
    unsafe { trap_shake_view(actor.key(), power) }
}

pub(crate) fn center(_: Records<'_>, player: u32) -> Vec3 {
    let mut point = [0; 3];
    // SAFETY: the fixture fills three local words before returning.
    unsafe {
        fc_effect_center(player, &mut point);
    }
    point
}
