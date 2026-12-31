//! The v1 recorder observes each world update. Live comparisons also see
//! completed passes while the world is held. Neither can advance the game.
#![forbid(unsafe_code)]
#[cfg(any(test, not(feature = "module-tests")))]
pub(crate) mod checkpoint;
#[cfg(any(test, not(feature = "module-tests")))]
pub mod contacts;
pub mod picture;
pub mod start;
use crate::{
    actors::{self, Actor, class, handler},
    camera::VIEW,
    contacts::vector,
    mission::assault::{Account, Force, POST_OWNERS},
    mission::phase::PHASE,
    random::Streams,
    records::Records,
};
use core::fmt;

fn mix(hash: u32, value: u32) -> u32 {
    (hash ^ value).wrapping_mul(16_777_619)
}

// Historical quirk of the file format. Each digest starts with the
// *other* stream's cursor. Neither stream is modified.
fn random_digests(rings: [(&[u32; 20], u32); 2]) -> [u32; 2] {
    let [(first, a), (second, b)] = rings;
    [
        first.iter().copied().fold(b, mix),
        second.iter().copied().fold(a, mix),
    ]
}

pub struct Position {
    tick: u32,
    phase: u32,
    xyz: [i32; 3],
    hp: i16,
    funds: i32,
    enemy: i32,
    ground: i32,
    air: i32,
    owners: [u32; 4],
}

impl Position {
    pub fn read(r: Records<'_>, tick: u32, session: u32) -> Self {
        let player = Actor::at(r.player_key(0));
        Self {
            tick,
            phase: r.u32(PHASE),
            xyz: player.map_or([0; 3], |p| p.position(r)),
            hp: player.map_or(0, |p| p.health(r)),
            funds: r.u32(session + Account::Funds.offset(0)) as i32,
            enemy: r.u32(session + Account::Funds.offset(1)) as i32,
            ground: r.u32(session + Force::Ground.reserved(0)) as i32,
            air: r.u32(session + Force::Air.reserved(0)) as i32,
            owners: core::array::from_fn(|i| r.u32(session + POST_OWNERS + 4 * i as u32)),
        }
    }
}

impl fmt::Display for Position {
    fn fmt(&self, out: &mut fmt::Formatter<'_>) -> fmt::Result {
        // Old recordings label the player's Z coordinate as X.
        let [z, y, x] = self.xyz;
        let [a, b, c, d] = self.owners;
        write!(
            out,
            "tick={} phase={} x={x} y={y} z={z} hp={} funds={} enemy={} ground={} air={} owners={a},{b},{c},{d}",
            self.tick, self.phase, self.hp, self.funds, self.enemy, self.ground, self.air
        )
    }
}

pub struct Evidence {
    pub position: Position,
    pub rng: [u32; 2],
}

impl Evidence {
    pub fn read(r: Records<'_>, tick: u32, session: u32, streams: &Streams) -> Self {
        Self {
            position: Position::read(r, tick, session),
            rng: random_digests(streams.rings()),
        }
    }
}

// Breakup actors inherit stale maximum health from recycled storage.
// Legacy recordings compare both halves. Newer files explicitly opt out.
fn health(debris: bool, kind: u8, method: u32, word: u32) -> u32 {
    if debris && kind == class::BREAKUP && method == handler::BREAKUP {
        word & 0xffff
    } else {
        word
    }
}

struct Entry {
    id: u16,
    uid: u32,
    kind: u8,
    team: u8,
    method: u32,
    health: u32,
    position: [i32; 3],
    inbox: [u16; 4],
}

impl Entry {
    fn read(r: Records<'_>, actor: Actor) -> Self {
        let key = actor.key();
        let mut inbox = [0; 4];
        // Unused slots, including the argument to the first zero command,
        // are not live data. Some are left over from the previous actor.
        for (i, pair) in inbox.iter_mut().enumerate() {
            let at = key + 12 + i as u32 * 2;
            if r.u8(at) == 0 {
                break;
            }
            *pair = r.u16(at);
        }
        Self {
            id: actor.number(r) & 32767,
            uid: actor.id(r),
            kind: actor.class(r),
            team: r.u8(key + 24),
            method: actor.handler(r),
            health: r.u32(key + 28),
            position: vector(r, key + 80),
            inbox,
        }
    }
    fn commands(&self) -> impl Iterator<Item = u16> {
        self.inbox.iter().copied().take_while(|&pair| pair != 0)
    }
    fn digest(&self, hash: u32, debris: bool) -> u32 {
        self.commands()
            .map(u32::from)
            .chain([
                self.id as u32,
                self.kind as u32,
                self.team as u32,
                self.uid,
                health(debris, self.kind, self.method, self.health),
            ])
            .chain(self.position.map(|x| x as u32))
            .fold(hash, mix)
    }
    fn trace(&self, slot: usize) {
        struct Queue<'a>(&'a Entry);
        impl fmt::Display for Queue<'_> {
            fn fmt(&self, out: &mut fmt::Formatter<'_>) -> fmt::Result {
                for pair in self.0.commands() {
                    write!(out, "{pair:04x}")?
                }
                Ok(())
            }
        }
        let [x, y, z] = self.position;
        crate::log!(
            "initial actor slot={slot} uid={} id={} class={} team={} health={:08x} pos={x:08x},{y:08x},{z:08x} queue={}",
            self.uid,
            self.id,
            self.kind,
            self.team,
            self.health,
            Queue(self)
        );
    }
}

#[derive(Default)]
pub struct Audit {
    pub last_id: u32,
    /// Older recordings include every tag. Newer ones bound spawn events
    /// by the last ID issued before writing this tick.
    pub spawn_ceiling: Option<u32>,
    pub debris: bool,
    pub trace: bool,
}

impl Audit {
    /// Compare every actor with the previous tick's high water mark. A
    /// single update can add several IDs in descending order. Death tags
    /// two existing IDs above the current serial. Hash them as stored.
    pub fn write(
        &mut self,
        r: Records<'_>,
        evidence: &Evidence,
        mut emit: impl FnMut(u8, fmt::Arguments<'_>),
    ) {
        let tick = evidence.position.tick;
        let ceiling = self.spawn_ceiling.unwrap_or(u32::MAX);
        let previous = self.last_id;
        let mut hash = 2_166_136_261;
        let mut count = 0;
        for (slot, actor) in actors::roster(r).take(4096).enumerate() {
            count += 1;
            if actor.id(r) == 0 {
                continue;
            }
            let e = Entry::read(r, actor);
            if e.uid > previous && e.uid <= ceiling {
                self.last_id = self.last_id.max(e.uid);
                if tick > 1 {
                    emit(
                        b'E',
                        format_args!(
                            "tick={tick} kind=spawn id={} class={} team={} uid={}",
                            e.id, e.kind, e.team, e.uid
                        ),
                    );
                }
            }
            if self.trace && tick == 1 {
                e.trace(slot)
            }
            hash = e.digest(hash, self.debris);
        }
        let view = r.u32(VIEW);
        let pitch = if view == 0 {
            0
        } else {
            r.u32(view + 28) as i32
        };
        let [a, b] = evidence.rng;
        emit(
            b'P',
            format_args!(
                "{} actors={hash:08x} count={count} rng1={a:08x} rng2={b:08x} camera={pitch}",
                evidence.position
            ),
        );
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn streams_are_paired_with_the_other_draw_counter() {
        let first = core::array::from_fn(|i| 0x80000000u32 + 17 * i as u32);
        let second = core::array::from_fn(|i| 0x10203040u32 + 31 * i as u32);
        for (a, b, expected) in [
            (3, 17, [0x4d5f4bcd, 0x26eddb4b]),
            (17, 3, [0x2d1343a7, 0x9727d559]),
            (20, 0, [0x18436c00, 0xdb53e3d8]),
            (0, 20, [0x61724cf4, 0x175c63cc]),
        ] {
            assert_eq!(random_digests([(&first, a), (&second, b)]), expected);
        }
    }

    #[test]
    fn only_a_fragment_can_ignore_recycled_maximum_health() {
        for raw in [0x1090791c, 0x10d0791c, 0x1110791c] {
            assert_eq!(health(true, 4, handler::BREAKUP, raw), 0x791c);
            assert_eq!(health(true, 4, handler::BREAKUP, raw ^ 0x8000), 0xf91c);
            assert_eq!(health(true, 5, handler::BREAKUP, raw), raw);
            assert_eq!(health(true, 4, handler::SHOT, raw), raw);
            assert_eq!(health(false, 4, handler::BREAKUP, raw), raw);
        }
    }

    #[test]
    fn legacy_text_and_digest_keep_their_distinct_axis_orders() {
        fixture(0x500000, 0x20000, |r| {
            let p = 0x500041;
            let session = 0x510008;
            r.set_u32(PHASE, crate::mission::phase::PLAY);
            r.set_player(0, p);
            for (off, word) in [
                (4, handler::BREAKUP),
                (8, 0x80004b),
                (28, 0x1254fffa),
                (80, 42),
                (84, (-56i32) as u32),
                (88, 19),
            ] {
                r.set_u32(p + off, word);
            }
            for (off, word) in [
                (12, 0x017a),
                (14, 0x0246),
                (16, 0xff00),
                (18, 0xabcd),
                (20, 0x800b),
            ] {
                r.set_u16(p + off, word);
            }
            r.set_u8(p + 22, 4);
            r.set_u8(p + 24, 2);
            for (offset, word) in [
                (100, 23),
                (104, 82),
                (108, 9),
                (112, 8),
                (160, 0),
                (164, 1),
                (168, 2),
                (172, 3),
            ] {
                r.set_u32(session + offset, word);
            }
            assert_eq!(
                Position::read(r, 37, session).to_string(),
                "tick=37 phase=4 x=19 y=-56 z=42 hp=-6 funds=23 enemy=82 ground=9 air=8 owners=0,1,2,3"
            );
            r.set_player(0, 0);
            assert_eq!(
                Position::read(r, 39, session).to_string(),
                "tick=39 phase=4 x=0 y=0 z=0 hp=0 funds=23 enemy=82 ground=9 air=8 owners=0,1,2,3"
            );
            let digest = |debris| Entry::read(r, Actor::at(p).unwrap()).digest(2166136261, debris);
            assert_eq!(digest(false), 0xcc83ad64);
            assert_eq!(digest(true), 0x4cefad64);
            r.set_u32(p + 4, handler::SHOT);
            assert_eq!(digest(true), 0xcc83ad64);
            r.set_u16(p + 16, 0);
            r.set_u16(p + 18, 0x0191);
            assert_eq!(digest(true), 0xcc83ad64);
            r.set_u16(p + 16, 0x1025);
            assert_eq!(digest(true), 0xb4c28a3a);
        });
    }

    #[test]
    fn descending_spawns_share_the_previous_tick_and_skip_death_tags() {
        fixture(0x4a0000, 0x80000, |r| {
            r.set_u32(actors::HEAD, 0x500000);
            for (n, id) in [18, 0x800007, 15, 0, 9].into_iter().enumerate() {
                let key = 0x500000 + n as u32 * 256;
                r.set_u32(key, if n < 4 { key + 256 } else { 0 });
                r.set_u32(key + 8, id);
            }
            let streams = Streams::from_seed(22);
            let e = Evidence::read(r, 2, 0x500500, &streams);
            let mut audit = Audit {
                last_id: 10,
                spawn_ceiling: Some(20),
                ..Default::default()
            };
            let mut rows = Vec::new();
            audit.write(r, &e, |k, args| rows.push((k, args.to_string())));
            assert_eq!(audit.last_id, 18);
            assert_eq!(rows.len(), 3);
            assert!(rows[0].1.ends_with(" uid=18") && rows[1].1.ends_with(" uid=15"));
            assert!(rows[2].1.contains(" count=5 "));
        });
    }
}
