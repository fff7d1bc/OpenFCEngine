//! A walk or hover substep first resolves hits from the last grid pass,
//! then sweeps the four footprint corners. Both queue impulses for the
//! next substep, which may still be part of the current simulation tick.
#![forbid(unsafe_code)]
use crate::actors::fields::{CONTACT_DAMAGE, MODEL};
use crate::actors::pilots::{BLOCK as PROFILE, INDEX};
use crate::actors::{Actor, PLAYER_COUNT};
use crate::contacts::{self, Shape, store_vector};
use crate::geometry::{Vec3, distance2};
use crate::records::Records;
use core::array::from_fn;

pub mod drive;
mod push;
mod sweep;

pub use sweep::refresh_shape;

const TURN: u32 = 184;
const HIDDEN: u32 = 4;
const HISTORY: u32 = 0xec;
const PUSH: u32 = 0x150;
const COLLIDER: u32 = 0x25c;

#[derive(Default, Clone, Copy)]
pub struct WallHit {
    pub point: Vec3,
    pub surface: u32,
}

pub type Footprint = [Vec3; 4];

pub trait World {
    fn hit(&mut self, player: Actor, amount: i32, source: u32);
    fn edges(&mut self, _r: Records<'_>, previous: &Footprint, current: &Footprint)
    -> [WallHit; 8];
}

fn add(r: Records<'_>, key: u32, amount: i32) {
    r.set_u32(key, r.u32(key).wrapping_add_signed(amount));
}

// The private and actor shape records can overlap. Finish each read before the
// corresponding write. The center is read after the pose is published.
fn copy_words<const N: usize>(r: Records<'_>, from: u32, to: u32) {
    let words: [u32; N] = from_fn(|i| r.u32(from + 4 * i as u32));
    for (i, word) in words.into_iter().enumerate() {
        r.set_u32(to + 4 * i as u32, word);
    }
}

fn touch(
    r: Records<'_>,
    world: &mut impl World,
    player: Actor,
    collider: Shape,
    source: Actor,
    other: Shape,
) -> u32 {
    let flags = source.flags(r);
    let [x, y, z] = collider.center(r);
    let [ox, oy, oz] = other.center(r);
    let horizontal = distance2(x.wrapping_sub(ox), z.wrapping_sub(oz));
    if !contacts::bounds_overlap(r, collider, other, horizontal, y.wrapping_sub(oy)) {
        return 0;
    }
    let mask = contacts::model_overlap(r, collider.key(), other.key());
    if mask == 0 {
        return 0;
    }

    // Damage and identity are sampled after the shape test. A hit can
    // change the source or player, but the original flags set strength.
    let damage = i32::from(r.u16(source.key() + CONTACT_DAMAGE) as i16);
    world.hit(player, damage, source.id(r));
    push::queue(r, player, other, mask, flags);
    1
}

fn actor_contacts(r: Records<'_>, world: &mut impl World, player: Actor) -> u32 {
    let profile = r.u32(player.key() + PROFILE);
    let slot = || r.u8(profile + INDEX) as i8 as u32;
    let ring = contacts::contact_ring(slot());
    if r.u8(ring) == 0 && r.u32(PLAYER_COUNT) == 1 {
        return 0;
    }
    let shape = player.key() + MODEL;
    let collider = Shape::at(profile + COLLIDER);
    copy_words::<12>(r, shape + contacts::BASIS, collider.key() + contacts::BASIS);
    copy_words::<3>(
        r,
        shape + contacts::CENTER,
        collider.key() + contacts::CENTER,
    );

    // Snapshot the count, then read each physical slot on arrival. An
    // earlier damage callback can replace the next actor at the same key.
    let count = u32::from(r.u8(ring)).min(8);
    let mut hits = 0;
    for i in 0..count {
        let entry = ring + 4 + 8 * i;
        let source = Actor::at(r.u32(entry + 4)).expect("contact actor");
        if source.id(r) == r.u32(entry) {
            let other = Shape::at(source.key() + MODEL);
            hits += touch(r, world, player, collider, source, other);
        }
    }
    // A second player uses their private collider, outside the eight slots.
    if r.u32(PLAYER_COUNT) == 2 {
        let index = 1u32.wrapping_sub(slot());
        let peer = Actor::at(r.player_key(index)).expect("player peer");
        if peer.flags(r) & HIDDEN == 0 {
            let other = Shape::at(r.u32(peer.key() + PROFILE) + COLLIDER);
            hits += touch(r, world, player, collider, peer, other);
        }
    }
    hits
}

pub fn resolve(r: Records<'_>, world: &mut impl World, player: Actor) -> u32 {
    let hits = actor_contacts(r, world, player);
    sweep::walls(r, world, player, hits != 0);
    hits
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    const PLAYER: u32 = 0x4b0000;
    const STATE: u32 = 0x4b1000;
    const SOURCE: u32 = 0x4b2000;

    struct Terrain<'a> {
        records: Records<'a>,
        hits: u32,
    }

    impl World for Terrain<'_> {
        fn hit(&mut self, player: Actor, amount: i32, source: u32) {
            assert_eq!((player.key(), amount, source), (PLAYER, -2, 33));
            self.hits += 1;
            // Another callback can start a fresh ring during this sweep.
            self.records.set_u8(contacts::contact_ring(0), 0);
        }

        fn edges(
            &mut self,
            _r: Records<'_>,
            previous: &Footprint,
            current: &Footprint,
        ) -> [WallHit; 8] {
            assert_eq!(previous, current);
            assert_eq!(current[0], [-128, 2784, 256]);
            let mut hits = [WallHit::default(); 8];
            hits[0] = WallHit {
                point: [-10, 0, 0],
                surface: 1,
            };
            hits[7] = WallHit {
                point: [10, 0, 0],
                surface: 1,
            };
            hits
        }
    }

    #[test]
    fn form_change_and_wrapped_ring_feed_the_next_sweep() {
        fixture(0x4a0000, 0x80000, |r| {
            let actor = Actor::at(PLAYER).unwrap();
            let model = 0x4b3000;
            let table = 0x4b4000;
            let solid = 0x4b5000;
            r.set_u32(PLAYER + PROFILE, STATE);
            r.set_u32(PLAYER + MODEL, model);
            r.set_u32(model + 52, table);
            r.set_u32(STATE + 0x2dc, solid);
            r.set_u16(table + 8 + 6, 8);
            r.set_u16(table + 8 + 10, 16);
            for i in 0..3 {
                r.set_u32(PLAYER + MODEL + contacts::BASIS + 16 * i, 65536);
            }
            r.set_u32(PLAYER + 168, 65536);
            refresh_shape(r, actor, 0);
            assert_eq!(r.u16(STATE + COLLIDER + contacts::HEIGHT), 294);
            assert_eq!(r.u16(solid + 8 + 2), 319);

            let ring = contacts::contact_ring(0);
            r.set_u32(PLAYER_COUNT, 1);
            r.set_u8(ring, 255);
            r.set_u32(SOURCE + 8, 33);
            r.set_u16(SOURCE + CONTACT_DAMAGE, (-2i16) as u16);
            for i in 0..8 {
                r.set_u32(ring + 4 + 8 * i, 33);
                r.set_u32(ring + 8 + 8 * i, SOURCE);
            }
            let mut world = Terrain {
                records: r,
                hits: 0,
            };
            assert_eq!(resolve(r, &mut world, actor), 8);
            assert_eq!(world.hits, 8);
            // The last hit wins, with a single doubling for actor contact.
            assert_eq!(r.u32(STATE + PUSH) as i32, -0x48000);
            assert_eq!(resolve(r, &mut world, actor), 0);
            assert_eq!(r.u32(STATE + PUSH) as i32, -3 * 0x24000);

            refresh_shape(r, actor, 65536);
            assert_eq!(r.u16(STATE + COLLIDER + contacts::HEIGHT), 115);
            assert_eq!(r.u16(solid + 8 + 2), 115);
            assert_eq!(r.u16(solid + 8 + 6), 10);
            assert_eq!(r.u16(solid + 8 + 10), 32);
        });
    }
}
