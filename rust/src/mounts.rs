//! The upper body follows a socket on the walker. Two heavy weapons
//! inherit different joints, and the gun follows the upper body itself.
#![forbid(unsafe_code)]
use crate::actors::Actor;
use crate::actors::fields::{DIRECTION, SPEED};
use crate::actors::pilots::{BLOCK as PLAYER, HEADING, OWNER, TargetLock};
use crate::contacts::{Shape, store_vector, vector};
use crate::geometry::{Joint, Pose, Rig, Vec3, distance2, heading, product, world_axes};
use crate::records::Records;
use core::array::from_fn;

const AIM_YAW: u32 = 190;
const AIM_PITCH: u32 = 192;
const ROLL: u32 = 240;

const TIMERS: u32 = 372;
pub const MODEL_BYTES: u32 = 76;
pub const LEFT: u32 = 376;
pub const RIGHT: u32 = LEFT + MODEL_BYTES;
pub const GUN: u32 = RIGHT + MODEL_BYTES;

fn signed(r: Records<'_>, key: u32) -> i32 {
    i32::from(r.u16(key) as i16)
}

/// Mounts aim before this turn's tracking pass. Last turn's slot may have changed hands.
fn target(r: Records<'_>, player: u32) -> Option<Actor> {
    let lock = TargetLock::read(r, player)?;
    if lock.is_current(r) {
        Some(lock.target)
    } else {
        lock.clear(r);
        None
    }
}

fn aim(r: Records<'_>, body: Actor, player: u32, origin: Vec3) -> (i32, i32) {
    let base = signed(r, body.key() + HEADING);
    let (yaw, pitch) = if let Some(target) = target(r, player) {
        let center = target.shape().center(r);
        let [dx, dy, dz] = from_fn(|i| center[i].wrapping_sub(origin[i]));
        // Heading keeps twelve fractional bits. Negate before shifting
        // for pitch, and resolve the exact half-turn towards the right.
        let pitch = heading(r, distance2(dx, dz), dy).wrapping_neg() >> 12;
        let delta = ((heading(r, dz, dx) >> 12) - base) & 4095;
        let yaw = if delta > 2048 { delta - 4096 } else { delta };
        (yaw.clamp(-128, 128), pitch.clamp(-400, 400))
    } else {
        (0, 0)
    };
    let approach = |offset, requested: i32| {
        let key = body.key() + offset;
        let old = signed(r, key);
        let next = old + (requested - old).clamp(-24, 24);
        r.set_u16(key, next as u16);
        next
    };
    let pitch = approach(AIM_PITCH, pitch);
    (base + approach(AIM_YAW, yaw), pitch)
}

fn pose_weapons(r: Records<'_>, upper: Shape, weapons: [Shape; 2]) {
    const HIERARCHY: u32 = 20;
    const CHANNELS: u32 = 24;
    let model = r.u32(upper.key());
    let first = r.u32(model + HIERARCHY);
    let channels = r.u32(model + CHANNELS);
    let frame = upper.frame(r);
    let mut poses = [Pose::default(); 6];
    poses[0] = upper.pose(r);
    for part in 1..=5 {
        let joint = Joint(first + (part - 1) * Joint::BYTES);
        let depth = joint.slot(r) as usize;
        if depth >= poses.len() {
            break;
        }
        let local = joint.local(r, channels, frame, Rig::Signed);
        let parent = if depth == 0 { local } else { poses[depth - 1] };
        let pose = parent.child(local);
        poses[depth] = pose;
        // A terminal descriptor leaves the previous mount in place.
        if joint.last(r) {
            break;
        }
        let mount = match part {
            3 => weapons[1],
            5 => weapons[0],
            _ => continue,
        };
        mount.set_basis(r, pose.basis);
        mount.set_origin(r, pose.origin);
    }
    for weapon in weapons {
        weapon.refresh_center(r);
    }
}

fn recoil(r: Records<'_>, weapon: Shape, timer: u32, elapsed: u32) {
    let old = signed(r, timer);
    if old <= 0 {
        return;
    }
    let remaining = old.wrapping_sub(elapsed as i32).max(0);
    if remaining != 0 {
        // Two integer slopes meet at 88 ticks. Recoil moves the visual
        // origin along the weapon's forward axis after its center is set.
        let offset = if remaining > 88 {
            (remaining - 132) << 4
        } else {
            (remaining << 3).wrapping_neg()
        };
        let pose = weapon.pose(r);
        let position = from_fn(|i| pose.origin[i].wrapping_add(product(pose.basis[2][i], offset)));
        weapon.set_origin(r, position);
    }
    r.set_u16(timer, remaining as u16);
}

pub fn update(r: Records<'_>, proxy: Actor, elapsed: u32) {
    #[cfg(all(feature = "module-tests", not(test)))]
    if crate::module_tests::mounts::observe_mounts(proxy, elapsed) {
        return;
    }
    let body = Actor::at(r.u32(proxy.key() + OWNER)).expect("upper body needs an owner");
    let upper = proxy.shape();
    r.set_u32(proxy.key() + SPEED, r.u32(body.key() + SPEED));
    let origin = body.shape().socket(r, 0);
    upper.set_origin(r, origin);
    let player = r.u32(body.key() + PLAYER);
    let (yaw, pitch) = aim(r, body, player, origin);
    let basis = world_axes(r, yaw, pitch, signed(r, body.key() + ROLL));
    upper.set_basis(r, basis);
    store_vector(
        r,
        proxy.key() + DIRECTION,
        vector(r, body.key() + DIRECTION),
    );
    upper.refresh_center(r);

    let weapons = [Shape::at(player + LEFT), Shape::at(player + RIGHT)];
    pose_weapons(r, upper, weapons);
    for (side, weapon) in weapons.into_iter().enumerate() {
        recoil(r, weapon, player + TIMERS + 2 * side as u32, elapsed);
    }

    let gun = Shape::at(player + GUN);
    gun.set_basis(r, basis);
    gun.set_origin(r, upper.socket(r, 2));
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::actors::fields;
    use crate::actors::pilots::{EXCLUDE, TARGET, TARGET_ID};
    use crate::records::fixture;
    const BODY: u32 = 0x4b0000;
    const PROXY: u32 = 0x4b1000;
    const PILOT: u32 = 0x4b2000;
    const OTHER: u32 = 0x4b3000;
    const MODEL: u32 = 0x4b4000;
    const BOXES: u32 = 0x4b5000;
    const PARTS: u32 = 0x4b6000;
    const POINTS: u32 = 0x4b7000;

    #[test]
    fn mount_lookup_checks_the_full_id_without_reading_target_flags() {
        fixture(BODY, 65536, |r| {
            // Only the ID fits at the end of the page. Acquisition and
            // tracking have their own rules for flags and signed IDs.
            let key = BODY + 65536 - fields::ID - 4;
            assert!(!r.readable(key + fields::FLAGS, 4));
            r.set_u32(PILOT + TARGET, key);
            for id in [0, 0x8000_0011, u32::MAX] {
                r.set_u32(PILOT + TARGET_ID, id);
                r.set_u32(key + fields::ID, id);
                assert_eq!(target(r, PILOT), Actor::at(key));
            }
        });
    }

    #[test]
    fn exact_half_turn_and_slot_reuse() {
        fixture(0x480000, 0x40000, |r| {
            let upper = Actor::at(PROXY).unwrap();
            r.set_u32(PROXY + OWNER, BODY);
            r.set_u32(BODY + PLAYER, PILOT);
            r.set_u32(PILOT + TARGET, OTHER);
            r.set_u32(PILOT + TARGET_ID, 0x11001);
            r.set_u32(PILOT + EXCLUDE, PROXY);
            r.set_u32(OTHER + 8, 0x11001);
            r.set_u32(OTHER + 100, (-65536i32) as u32);
            for shape in [upper.shape().key(), PILOT + LEFT, PILOT + RIGHT] {
                r.set_u32(shape, MODEL);
            }
            r.set_u32(MODEL + 52, BOXES);
            r.set_u32(MODEL + 12, 0x0200_0000);
            r.set_u32(MODEL + 56, POINTS);
            r.set_u32(MODEL + 20, PARTS);
            r.set_u8(PARTS, 6);
            // Empty knots give the exact quarter and half turns.
            for expected in [24, 48, 72, 96, 120, 128, 128] {
                update(r, upper, 1);
                assert_eq!(signed(r, BODY + AIM_YAW), expected);
            }
            r.set_u32(OTHER + 8, 0x21001);
            update(r, upper, 1);
            assert_eq!(signed(r, BODY + AIM_YAW), 104);
            assert_eq!(r.u32(PILOT + TARGET), 0);
            assert_eq!(r.u32(PILOT + TARGET_ID), 0x11001);
            assert_eq!(r.u32(PILOT + EXCLUDE), PROXY);
        });
    }

    #[test]
    fn recoil_slopes_meet_before_the_final_expiry() {
        fixture(0x4b0000, 65536, |r| {
            let gun = Shape::at(PILOT + RIGHT);
            let timer = PILOT + TIMERS + 2;
            gun.set_basis(r, world_axes(r, 0, 0, 0));
            for (old, elapsed, remain, offset) in [
                (-1, 10, -1, 0),
                (0, 10, 0, 0),
                (1, 8, 0, 0),
                (8, 8, 0, 0),
                (95, 8, 87, -696),
                (96, 8, 88, -704),
                (97, 8, 89, -688),
                (140, 8, 132, 0),
                (141, 8, 133, 16),
                (87, u32::MAX, 88, -704),
            ] {
                gun.set_origin(r, [8, -15, 400]);
                r.set_u16(timer, old as u16);
                recoil(r, gun, timer, elapsed);
                assert_eq!(signed(r, timer), remain);
                assert_eq!(gun.pose(r).origin, [8, -15, 400 + offset]);
            }
        });
    }

    #[test]
    fn rigid_socket_uses_the_signed_frame_and_vertex_index() {
        fixture(0x4b0000, 65536, |r| {
            let shape = Shape::at(PROXY + 40);
            shape.set_basis(r, world_axes(r, 0, 0, 0));
            shape.set_origin(r, [10, 20, 30]);
            assert_eq!(shape.socket(r, 2), [10, 20, 30]);
            r.set_u32(shape.key(), MODEL);
            r.set_u16(shape.key() + 72, u16::MAX);
            r.set_u8(MODEL + 48 + 2, 3);
            r.set_u32(MODEL + 28, PARTS);
            r.set_u32(PARTS, POINTS);
            r.set_u16(POINTS + 4 + 3 * 8, 3);
            r.set_u16(POINTS + 6 + 3 * 8, 0x8000);
            r.set_u16(POINTS + 8 + 3 * 8, 0xffff);
            assert_eq!(shape.socket(r, 2), [58, 20 - 524288, 14]);
        });
    }
}
