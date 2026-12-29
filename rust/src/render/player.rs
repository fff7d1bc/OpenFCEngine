//! The visible player is assembled from two actors and three mounted
//! models. The pilot and proxy lend different live flag words. The gun
//! gets an unshifted texture even when the pilot is blinking.
use crate::actors::pilots::BLEND;
use crate::{
    actors::{
        Actor, CLOCK,
        pilots::{self, BLINK, RESPAWN},
    },
    contacts::Shape,
    geometry::Vec3,
    mounts::{GUN, LEFT, RIGHT},
    records::Records,
    render::{
        effects::{Light, Lighting, camera},
        glow::Glow,
        packet::{self, Packet},
        projection::{self, Clip, Frustum},
    },
};

mod flash;
mod marker;
#[cfg(test)]
mod tests;

const BEACON_COLOUR: u32 = 0x48c4e0;
const BEACON_SOCKETS: u32 = 0x48c4e4;
const BEACON_EDGE: u32 = 0x4a2bf8;

pub trait Scene: Lighting {
    fn uv(&self, r: Records<'_>, shifts: (u8, u8));
    fn present(&self, r: Records<'_>, shape: Shape, owner: Actor, groups: u8);
    fn socket(&self, r: Records<'_>, shape: Shape, slot: u32) -> Vec3;
    fn random(&self) -> u32;
}

fn groups(blend: u32) -> [u8; 2] {
    // At either endpoint one set of parts disappears. Between forms,
    // or when the animation overshoots, both must remain visible.
    match blend {
        0 => [3, 5],
        65536 => [5, 11],
        _ => [7, 15],
    }
}

fn beacons(r: Records<'_>, scene: &impl Scene, gun: Shape) {
    let animation = r.u32(r.u32(gun.key()) + 8);
    let count = u32::from(r.u8(animation + 12));
    let mut phase = 0;
    for i in 0..2 {
        let frame = u32::from(r.u8(animation + 13)) + phase;
        let level = frame
            .checked_rem(count)
            .map_or(0, |step| step * 127 / count);
        r.set_u8(BEACON_COLOUR + 2, 0);
        r.set_u8(BEACON_COLOUR + 3, 0);
        r.set_u8(BEACON_COLOUR + 1, level as u8);
        let socket = scene.socket(r, gun, r.u8(BEACON_SOCKETS + i).into());
        let mut point = camera(r, socket, None).origin.map(|v| (v >> 4) as i16);
        if projection::clip(r, point.map(i32::from), 1024, Frustum::PackedCenter, |x| x)
            != Clip::Inside
        {
            continue;
        }
        scene.point(r, &mut point);
        let first = r.u32(packet::CURSOR);
        Glow {
            star: false,
            primary: r.u32(BEACON_COLOUR),
            secondary: r.u32(BEACON_EDGE),
            cap: 4,
            size: 64,
            bias: 512,
            phase: 0,
        }
        .draw(r, point);
        if r.u32(packet::CURSOR) > first {
            scene.emit(Light::Beacon, socket, 0, r.u32(Packet(first).colour(0)));
        }
        // The second sample moves half a cycle only when the first
        // reached the fan request, even if it drew no packets.
        phase += count >> 1;
    }
}

pub fn draw(r: Records<'_>, scene: &impl Scene, proxy: Actor) {
    let pilot = Actor::at(pilots::owner(r, proxy)).expect("live player proxy");
    let player = r.u32(pilot.key() + pilots::BLOCK);
    if r.u16(player + RESPAWN) as i16 > 0 {
        return;
    }

    let (u, mut v) = pilot.shifts(r);
    if r.u16(player + BLINK) as i16 > 0 {
        v = ((r.u32(CLOCK) >> 2) & 63) as u8;
    }
    scene.uv(r, (u, v));
    let [base, upper] = groups(r.u32(player + BLEND));
    scene.present(r, pilot.shape(), pilot, base);
    scene.present(r, proxy.shape(), proxy, upper);
    for mount in [LEFT, RIGHT] {
        scene.present(r, Shape::at(player + mount), proxy, 1);
    }
    scene.uv(r, (0, 0));
    let gun = Shape::at(player + GUN);
    scene.present(r, gun, proxy, 1);
    marker::draw(r, scene, pilot, player);
    beacons(r, scene, gun);
    flash::draw(r, scene, player);
}
