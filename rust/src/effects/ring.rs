//! A damaging ring covers only the band since its last strike. A hit can
//! change the radius, start another effect, or redirect the active list.
use super::{
    ATTACHMENT, AUXILIARY, DEFER, DEFINITION, FLAGS, METHOD, MODE, POLICY, POSE, REMOVE, Storage,
    WIDTH, World, pose,
};
use crate::{
    actors::Actor,
    contacts::{store_basis, vector},
    damage::area::{Blast, Pattern},
    geometry::{sincos, world_axes},
    pool::Route,
    records::Records,
};

pub trait Events: Storage {
    fn strike(&self, center: u32, blast: Blast);
}

use crate::mission::flow::frame::SERIAL as FRAME;
pub(crate) const DIVISIONS: u32 = 100;
const SPEED: u32 = 104;
const DRAG: u32 = 106;
const LIMIT: u32 = 110;
pub(crate) const BAND_WIDTH: u32 = 112;
const TILE: u32 = 114;
const TILE_COUNT: u32 = 116;
const TILE_TIME: u32 = 118;
const START_U: u32 = 120;
const START_V: u32 = 122;
pub(crate) const U: u32 = 124;
pub(crate) const V: u32 = 126;
pub(crate) const TILE_WIDTH: u32 = 128;
pub(crate) const TILE_HEIGHT: u32 = 130;
const COLUMNS: u32 = 132;
const FADE: u32 = 134;
pub(crate) const COLOR: u32 = 137;
const YAW: u32 = 144;
const PITCH: u32 = 146;
const SPIN: u32 = 148;
const TILT: u32 = 150;
pub(crate) const OPTIONS: u32 = 152;
const LAST_RADIUS: u32 = 154;
pub(crate) const DOME: u32 = 156;
pub(crate) const TEXTURED: u16 = 1;
pub(crate) const DOUBLE: u16 = 16;
pub(crate) const SPHERICAL: u16 = 64;
pub(crate) const HALF_ARC: u16 = 512;
pub(crate) const CONE: u16 = 1024;

fn channels(key: u32) -> impl Iterator<Item = u32> {
    [0, 1, 2, 4, 5, 6].map(|i| key + COLOR + i).into_iter()
}

fn fade_rate(r: Records<'_>, key: u32) -> u16 {
    if (r.u16(key + FADE) as i16) < 16 {
        return 0;
    }
    let peak = channels(key).map(|p| r.u8(p)).max().unwrap_or_default();
    let duration = i32::from(r.u16(r.u32(key + DEFINITION) + 72) as i16);
    let denominator = (duration * 2400) as u32;
    let scale = 0x8000_0000u32;
    let step = scale.checked_div(denominator).unwrap_or(scale);
    // Each shift discards its own remainder.
    ((step >> 4).wrapping_mul(peak.into()) >> 4) as u16
}

impl<H: Storage> World<'_, H> {
    pub fn create_ring(&self, def: u32) -> u32 {
        let r = self.r;
        let key = self.host.allocate(160, Route::High);
        if key == 0 {
            return 0;
        }
        // Every later instance sees the same rounded segment count.
        let count = ((r.u16(def + 64) as i16 / 8 * 8).max(8)) as u16;
        r.set_u16(def + 64, count);
        r.set_u16(key + DRAG, r.u16(def + 54));
        r.set_u16(key + SPEED, r.u16(def + 52));
        r.set_u16(key + DIVISIONS, count);
        r.set_u16(key + AUXILIARY, 0);
        r.set_u16(key + BAND_WIDTH, r.u16(def + 58));
        r.set_u16(key + LIMIT, r.u16(def + 56));
        r.set_u16(key + OPTIONS, r.u16(def + 82));
        for (i, dst) in channels(key).enumerate() {
            r.set_u8(dst, r.u8(def + 66 + i as u32));
        }
        r.set_u16(key + FADE, r.u16(def + 72));
        r.set_u8(key + 140, r.u8(def + 74));
        r.set_u16(key + TILE, 0);
        r.set_u16(key + TILE_TIME, 20);
        r.set_u16(key + TILE_COUNT, 5);
        for (i, value) in [0, 226, 0, 226, 32, 25, 5].into_iter().enumerate() {
            r.set_u16(key + START_U + 2 * i as u32, value);
        }
        pose::initialize(r, key, def);
        r.set_u32(key + METHOD, 1);
        for (dst, src) in [(YAW, 60), (PITCH, 62), (SPIN, 78), (TILT, 80), (WIDTH, 76)] {
            r.set_u16(key + dst, r.u16(def + src));
        }
        let flags = r.u16(key + OPTIONS);
        let mut segments = r.u16(key + DIVISIONS);
        if flags & DOUBLE != 0 {
            segments *= 2;
        }
        let textured = flags & TEXTURED != 0;
        r.set_u16(key + 8, if textured { 0 } else { segments });
        r.set_u16(key + 10, if textured { segments } else { 0 });
        key
    }

    fn start_ring(&self, key: u32) -> bool {
        let r = self.r;
        r.set_u16(key + FADE, fade_rate(r, key));
        r.set_u16(key + LAST_RADIUS, r.u16(key + WIDTH));
        let options = r.u16(key + OPTIONS);
        r.set_u16(key + TILE, 0);
        r.set_u16(key + TILE_TIME, 20);
        r.set_u16(key + U, r.u16(key + START_U));
        r.set_u16(key + V, r.u16(key + START_V));
        if options & SPHERICAL == 0 {
            return true;
        }
        let mut mode = 2;
        if options & 256 != 0 {
            mode |= 16;
        }
        if options & 128 != 0 {
            mode |= 1;
        }
        if r.u16(key + POLICY) & 0x104 != 0 {
            mode |= 8;
        }
        let dome = self.create_dome(256, mode);
        r.set_u32(key + DOME, dome);
        dome != 0
    }

    pub fn ring_method(&self, key: u32, method: u32) -> Option<u32> {
        Some(match method {
            0 => self.start_ring(key).into(),
            1 | 9 => 0,
            6 => (self.r.u16(key + FADE) == 0).into(),
            10 => {
                if self.r.u8(key + OPTIONS) & SPHERICAL as u8 != 0 {
                    self.release_dome(self.r.u32(key + DOME));
                }
                self.host.free(key);
                0
            }
            _ => return None,
        })
    }
}

fn delta(rate: u16, elapsed: u32) -> i32 {
    i32::from(rate as i16).wrapping_mul(elapsed as i32) >> 8
}

fn darken(r: Records<'_>, key: u32, elapsed: u32) -> bool {
    let rate = r.u16(key + FADE);
    if r.u8(key + OPTIONS) & TEXTURED as u8 != 0 || rate == 0 {
        return false;
    }
    let loss = delta(rate, elapsed);
    let mut exhausted = true;
    for dst in channels(key) {
        let color = i32::from(r.u8(dst));
        // Reaching zero exactly leaves this channel alive for one tick.
        exhausted &= loss > color;
        r.set_u8(dst, (color - loss).max(0) as u8);
    }
    exhausted
}

fn animate(r: Records<'_>, key: u32, elapsed: u32) {
    let remaining = r.u16(key + TILE_TIME).wrapping_sub(elapsed as u16) as i16;
    r.set_u16(key + TILE_TIME, remaining as u16);
    if remaining > 0 {
        return;
    }
    let overdue = remaining.unsigned_abs();
    let frame = r.u16(key + TILE).wrapping_add(1 + overdue / 20) as i16;
    let count = r.u16(key + TILE_COUNT) as i16;
    let columns = r.u16(key + COLUMNS) as i16;
    // Signed atlas cursors wrap towards zero, including zero-sized strips.
    let rem = |value: i16, modulus| {
        if modulus == 0 {
            -i16::from(value < 0)
        } else {
            value.wrapping_rem(modulus)
        }
    };
    let tile = rem(frame, count);
    let column = rem(tile, columns);
    let row = if columns == 0 {
        tile
    } else {
        tile.wrapping_div(columns)
    };
    r.set_u16(key + TILE_TIME, 20 - overdue % 20);
    r.set_u16(key + TILE, tile as u16);
    for (dst, start, offset, scale) in [
        (U, START_U, column, TILE_WIDTH),
        (V, START_V, row, TILE_HEIGHT),
    ] {
        let shift = (offset as u16).wrapping_mul(r.u16(key + scale));
        r.set_u16(key + dst, r.u16(key + start).wrapping_add(shift));
    }
}

fn expand(r: Records<'_>, key: u32, elapsed: u32) {
    let speed = r.u16(key + SPEED);
    r.set_u16(
        key + WIDTH,
        r.u16(key + WIDTH)
            .wrapping_add(delta(speed, elapsed) as u16),
    );
    let spin = r.u16(key + SPIN);
    let tilt = r.u16(key + TILT);
    if spin != 0 || tilt != 0 {
        let rotate = |offset, rate| {
            (i32::from(r.u16(key + offset) as i16) + i32::from(delta(rate, elapsed) as i16)) % 4096
        };
        let yaw = rotate(YAW, spin);
        let pitch = rotate(PITCH, tilt);
        r.set_u16(key + YAW, yaw as u16);
        r.set_u16(key + PITCH, pitch as u16);
        store_basis(r, key + POSE, world_axes(r, yaw, 1024 - pitch, 0));
    }
    let drag = r.u16(key + DRAG) as i16;
    if drag > 0 {
        let loss = i32::from(drag).wrapping_mul(elapsed as i32) >> 7;
        let speed = speed.wrapping_sub(loss as u16) as i16;
        if speed < 4096 {
            r.set_u16(key + DRAG, 0);
        }
        r.set_u16(key + SPEED, speed.max(4096) as u16);
    }
}

fn power(r: Records<'_>, key: u32) -> u16 {
    r.u16(r.u32(key + DEFINITION) + 46)
}

impl<H: Events> World<'_, H> {
    fn strike(&self, key: u32) {
        let r = self.r;
        let link = r.u32(key + ATTACHMENT);
        let source = if link == 0 { 0 } else { r.u32(link + 52) };
        let flags = r.u16(key + OPTIONS);
        let cone = flags & CONE != 0;
        let basis = pose::anchor(
            r,
            source,
            r.u16(key + POLICY).into(),
            cone,
            link,
            key + POSE,
        );
        let radius = i32::from(r.u16(key + WIDTH) as i16);
        let band = i32::from(r.u16(key + BAND_WIDTH) as i16);
        let outer = (radius + if flags & DOUBLE != 0 { 2 * band } else { band }) << 4;
        let owner = || {
            if link != 0 && r.u8(link + 56) == 0 {
                r.u32(link + 4)
            } else {
                0
            }
        };
        let (source, pattern) = if cone {
            let angle = if flags & HALF_ARC != 0 { 256 } else { 512 };
            (
                owner(),
                Pattern::Cone {
                    inner: (radius as u32) << 4,
                    direction: vector(r, basis + 24),
                    threshold: sincos(r, angle).1,
                },
            )
        } else {
            let mode = r.u8(key + MODE);
            let owner = if mode & 8 != 0 {
                r.player_key(0)
            } else if mode & 16 != 0 {
                r.player_key(1)
            } else {
                owner()
            };
            (
                owner,
                Pattern::Ring {
                    inner: (r.u16(key + LAST_RADIUS) as i16 as u32) << 4,
                    planes: ((flags >> 5) & 2) as u8,
                },
            )
        };
        self.host.strike(
            basis + 36,
            Blast {
                power: power(r, key).into(),
                radius: outer,
                source: Actor::at(source),
                pattern,
            },
        );
        // The hit can run actor code that resizes this wave.
        r.set_u16(key + LAST_RADIUS, r.u16(key + WIDTH));
    }

    pub fn update_rings(&self, mut key: u32, elapsed: u32) {
        let r = self.r;
        while key != 0 {
            if r.u8(key + FLAGS) & DEFER == 0 {
                let finish = || r.set_u8(key + FLAGS, r.u8(key + FLAGS) | REMOVE);
                if darken(r, key, elapsed) {
                    if power(r, key) != 0 {
                        self.strike(key);
                    }
                    finish();
                }
                animate(r, key, elapsed);
                expand(r, key, elapsed);
                if power(r, key) != 0 && r.u32(FRAME) & 3 == 3 {
                    self.strike(key);
                }
                let radius = r.u16(key + WIDTH);
                if radius as i16 >= r.u16(key + LIMIT) as i16 {
                    if power(r, key) != 0 && r.u16(key + LAST_RADIUS) != radius {
                        self.strike(key);
                    }
                    finish();
                }
            }
            key = r.u32(key);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    const KEY: u32 = 0x500000;

    #[test]
    fn exact_fade_boundary_survives_one_tick_and_keeps_the_gap_byte() {
        fixture(KEY, 160, |r| {
            r.set_u16(KEY + FADE, 128);
            for channel in channels(KEY) {
                r.set_u8(channel, 5);
            }
            r.set_u8(KEY + 140, 11);
            assert!(!darken(r, KEY, 10));
            assert!(channels(KEY).all(|c| r.u8(c) == 0));
            assert!(darken(r, KEY, 2));
            assert_eq!(r.u8(KEY + 140), 11);
        })
    }

    #[test]
    fn signed_tile_clock_advances_across_zero_and_multiple_periods() {
        fixture(KEY, 160, |r| {
            r.set_u16(KEY + TILE_TIME, 20);
            r.set_u16(KEY + TILE_COUNT, 5);
            r.set_u16(KEY + COLUMNS, 3);
            r.set_u16(KEY + TILE_WIDTH, 32);
            r.set_u16(KEY + TILE_HEIGHT, 25);
            r.set_u16(KEY + START_V, 226);
            animate(r, KEY, 80);
            assert_eq!((r.u16(KEY + TILE), r.u16(KEY + TILE_TIME)), (4, 20));
            assert_eq!((r.u16(KEY + U), r.u16(KEY + V)), (32, 251));
            animate(r, KEY, 21);
            assert_eq!((r.u16(KEY + TILE), r.u16(KEY + TILE_TIME)), (0, 19));
            r.set_u16(KEY + TILE, (-3i16) as u16);
            r.set_u16(KEY + COLUMNS, 0);
            animate(r, KEY, 19);
            assert_eq!(r.u16(KEY + TILE), (-2i16) as u16);
            assert_eq!((r.u16(KEY + U), r.u16(KEY + V)), ((-32i16) as u16, 176));
        })
    }

    use std::cell::{Cell, RefCell};

    struct Probe<'a> {
        r: Records<'a>,
        next: Cell<u32>,
        fail: u32,
        hits: Cell<usize>,
        freed: RefCell<Vec<u32>>,
    }

    impl Storage for Probe<'_> {
        fn allocate(&self, bytes: u32, route: Route) -> u32 {
            assert_eq!(route, Route::High);
            let slot = self.next.get();
            self.next.set(slot + 1);
            assert_eq!(bytes, [160, 28, 104, 40][slot as usize]);
            if self.fail == slot {
                0
            } else {
                KEY + slot * 256
            }
        }
        fn free(&self, key: u32) {
            self.freed.borrow_mut().push(key);
        }
        fn floor(&self, _: crate::geometry::Vec3) -> i32 {
            unreachable!()
        }
    }

    impl Events for Probe<'_> {
        fn strike(&self, center: u32, blast: Blast) {
            assert_eq!(center, KEY + POSE + 36);
            assert_eq!(blast.radius, 116 << 4);
            assert_eq!(blast.power, 400);
            let Pattern::Ring { inner, planes } = blast.pattern else {
                panic!()
            };
            assert_eq!((inner, planes), (100 << 4, 2));
            assert_eq!(blast.source.unwrap().key(), 77);
            self.hits.set(self.hits.get() + 1);
            self.r.set_u16(KEY + WIDTH, 119);
        }
    }

    #[test]
    fn dome_failure_releases_only_successfully_allocated_storage() {
        for (fail, expected) in [
            (0, vec![]),
            (1, vec![KEY]),
            (2, vec![KEY + 256, KEY]),
            (3, vec![KEY + 512, KEY + 256, KEY]),
            (4, vec![KEY + 512, KEY + 768, KEY + 256, KEY]),
        ] {
            fixture(0x480000, 0xa0000, |r| {
                let host = Probe {
                    r,
                    next: Cell::new(0),
                    fail,
                    hits: Cell::new(0),
                    freed: RefCell::default(),
                };
                let world = World { r, host };
                let def = KEY + 4096;
                r.set_u16(def + 46, 400);
                r.set_u16(def + 52, 4096);
                r.set_u16(def + 56, 116);
                r.set_u16(def + 64, 15);
                r.set_u16(def + 76, 100);
                r.set_u16(def + 82, SPHERICAL);
                let key = world.create_ring(def);
                assert_eq!(r.u16(def + 64), if fail == 0 { 15 } else { 8 });
                if fail != 0 {
                    r.set_u32(key + DEFINITION, def);
                    r.set_player(0, 77);
                    r.set_u8(key + MODE, 24);
                    r.set_u32(FRAME, 3);
                    assert_eq!(world.ring_method(key, 0), Some(u32::from(fail == 4)));
                    if fail == 4 {
                        world.update_rings(key, 1);
                        // A resize inside the periodic pass must not cause
                        // a second strike when the wave reaches its limit.
                        assert_eq!(world.host.hits.get(), 1);
                        assert_eq!(r.u16(key + LAST_RADIUS), 119);
                        assert_eq!(r.u8(key + FLAGS), REMOVE);
                    }
                    assert_eq!(world.ring_method(key, 10), Some(0));
                }
                assert_eq!(*world.host.freed.borrow(), expected);
            });
        }
    }
}
