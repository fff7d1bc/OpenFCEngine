//! Scripted weapon tests stop at the request. Production builds omit every
//! observer and call the Rust constructors directly.
use crate::{
    actors::Actor,
    geometry::Vec3,
    module_tests::launch::Moving,
    records::Records,
    weapons::launch::Spec,
    weapons::{Launch, Payload, Prediction},
};
use core::ptr;
#[repr(C)]
struct Field {
    amount: u32,
    slot: u32,
    source: u32,
    flags: u32,
    position: *mut Vec3,
}

unsafe extern "C" {
    fn fc_shot_spec(amount: u32) -> Spec;
    fn probe_launch_shot(shot: *const Moving) -> u32;
    fn fc_launch_mine(field: *const Field, velocity: *const Vec3, absolute: i32) -> u32;
    fn fc_launch_split(
        field: *const Field,
        target: u32,
        point: *const Vec3,
        kind: u8,
        effect: u8,
    ) -> u32;
    fn fc_launch_burst(field: *const Field) -> u32;
    fn probe_lead_point(
        origin: *const Vec3,
        out: *mut Vec3,
        speed: i32,
        reach: i32,
        target: *const Vec3,
        direction: *const Vec3,
        motion: i32,
    );
    fn fc_high_arc(
        speed: i32,
        out: *mut Vec3,
        origin: *const Vec3,
        target: *const Vec3,
        gravity: i32,
    );
    fn probe_acquire_target(actor: u32, automatic: u8);
    fn probe_normalize(direction: *mut Vec3, table: *const u16) -> i32;
}

pub(crate) fn normalize(mut point: Vec3) -> Vec3 {
    // SAFETY: the test observer only inspects the three coordinates.
    unsafe {
        probe_normalize(&mut point, ptr::null());
    }
    point
}

pub(crate) fn cycle(actor: Actor) {
    // SAFETY: only values cross this test call.
    unsafe { probe_acquire_target(actor.key(), 0) }
}

pub(crate) fn lead(p: Prediction) -> Vec3 {
    let mut out = [0; 3];
    // SAFETY: the collected vector inputs remain live through prediction.
    unsafe {
        probe_lead_point(
            &p.origin,
            &mut out,
            p.speed,
            p.reach,
            &p.point,
            &p.direction,
            p.motion,
        )
    }
    out
}

pub(crate) fn arc(speed: i32, origin: Vec3, target: Vec3, gravity: i32) -> Vec3 {
    let mut out = [0; 3];
    // SAFETY: the call completes before the local vectors expire.
    unsafe { fc_high_arc(speed, &mut out, &origin, &target, gravity) }
    out
}

pub(crate) fn launch(r: Records<'_>, l: &mut Launch, payload: Payload) -> u32 {
    let field = Field {
        amount: l.amount,
        slot: l.descriptor,
        source: l.source,
        flags: l.flags,
        position: &mut l.origin,
    };
    // SAFETY: all borrowed vectors live through this synchronous request.
    unsafe {
        match payload {
            Payload::Moving {
                direction,
                target,
                kind,
                options,
                selector,
                operand,
                effect,
            } => {
                let model = r.u32(l.descriptor);
                let shot = Moving {
                    spec: fc_shot_spec(l.amount),
                    model: if model != 0 { r.u32(model) } else { 0 },
                    source: l.source,
                    target,
                    flags: l.flags,
                    options,
                    position: &l.origin,
                    direction: &direction,
                    operand,
                    subtype: kind,
                    selector,
                    effect,
                };
                probe_launch_shot(&shot)
            }
            Payload::Mine { velocity, absolute } => fc_launch_mine(
                &field,
                velocity.as_ref().map_or(ptr::null(), ptr::from_ref),
                absolute.into(),
            ),
            Payload::Split {
                target,
                point,
                kind,
                effect,
            } => fc_launch_split(
                &field,
                target,
                point.as_ref().map_or(ptr::null(), ptr::from_ref),
                kind,
                effect,
            ),
            Payload::Burst => fc_launch_burst(&field),
        }
    }
}

// Patrol and deployment checks can change the selected attack while probing
// cadence. Keep these doubles out of the player and its import table.
pub(crate) fn check_weapon(weapon: u32, elapsed: u32, actor: u32, commit: bool) -> u8 {
    unsafe extern "C" {
        fn trap_update_cadence(w: u32, elapsed: u32, actor: u32, parent: u32, commit: u32) -> u8;
    }
    // SAFETY: the observer receives only scalar values.
    unsafe { trap_update_cadence(weapon, elapsed, actor, 0, commit.into()) }
}

pub(crate) fn fire_weapon(weapon: u32, actor: u32) {
    unsafe extern "C" {
        fn trap_fire_actor_weapon(w: u32, actor: u32, parent: u32, commit: u8) -> u8;
    }
    // SAFETY: the observer receives only scalar values.
    unsafe {
        trap_fire_actor_weapon(weapon, actor, actor, 1);
    }
}

// The linked tank case fails on any unexpected weapon update.
pub(crate) fn check_vehicle(weapon: u32, elapsed: u32, actor: u32) {
    unsafe extern "C" {
        fn fixture_update_cadence(w: u32, elapsed: u32, actor: u32, parent: u32, commit: u32)
        -> u8;
    }
    // SAFETY: the observer receives only scalar values.
    unsafe {
        fixture_update_cadence(weapon, elapsed, actor, 0, 1);
    }
}
