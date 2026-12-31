//! Choose who simulates, independently of the visible screen. Both
//! players share one ordered list. Crossing a camera edge changes nothing.
use super::{Actor, CLOCK, Records, SESSION, roster};
use crate::actors::fields;

use crate::camera::GUIDE;
const NEAR: i32 = 0x22000;
pub(super) const FORCE_ACTIVE: u32 = 8;
const HIT: u32 = 0x02000000;
const SELECTED: u32 = 0x20000000;
const PERIODIC: u32 = 0x00100000;
use crate::actors::storage::CHANNEL_ACTIVE;
const CAPTURE: u8 = 36;

#[derive(Clone, Copy)]
pub struct Center {
    pub x: u32,
    pub z: u32,
}

impl Center {
    pub(crate) fn of(r: Records<'_>, key: u32) -> Self {
        Self {
            x: r.u32(key + 80),
            z: r.u32(key + 88),
        }
    }
    pub(crate) fn distance(self, other: Self) -> i32 {
        // The major axis plus half the smaller axis rounded up. Both the
        // comparison and the truncated division are signed even at i32::MIN.
        let dx = (self.x.wrapping_sub(other.x) as i32).wrapping_abs();
        let dz = (self.z.wrapping_sub(other.z) as i32).wrapping_abs();
        dx.wrapping_add(dz).wrapping_sub(dx.min(dz) / 2)
    }
}

pub trait Events {
    fn start(&mut self, sound: u8, id: u32, pos: Center) -> i8;
    fn stop(&mut self, voice: i8);
    fn update(&mut self, voice: i8, pos: Center);
    fn run(&mut self, r: Records<'_>, actor: Actor, script: u32, dying: bool);
}

fn sound(r: Records<'_>, events: &mut impl Events, actor: Actor, nearby: bool) {
    let playing = actor.flags(r) & CHANNEL_ACTIVE != 0;
    let voice = actor.key() + fields::VOICE;
    if !nearby {
        if playing {
            events.stop(r.u8(voice) as i8);
            actor.set_flags(r, actor.flags(r) & !CHANNEL_ACTIVE);
        }
        return;
    }
    let sound = r.u8(actor.key() + fields::CHANNEL);
    if sound == 0 {
        return;
    }
    let pos = Center::of(r, actor.key());
    if playing {
        events.update(r.u8(voice) as i8, pos);
    } else {
        let handle = events.start(sound, actor.id(r), pos);
        r.set_u8(voice, handle as u8);
        if handle >= 0 {
            actor.set_flags(r, actor.flags(r) | CHANNEL_ACTIVE);
        }
    }
}

// Being in range clears the hit bit before the capacity check, even
// for the actor that overflows the array and forces another pass.
fn admission(flags: u32, distance: i32, radius: i32) -> u32 {
    if flags & FORCE_ACTIVE != 0 || distance < radius {
        (flags & !HIT) | SELECTED
    } else {
        flags & !SELECTED
    }
}

pub fn capacity(r: Records<'_>, split: bool) -> u32 {
    let session = r.u32(SESSION);
    if r.u32(session + 92) == 1 {
        254
    } else if r.u32(session + 12) != 2 {
        200
    } else if split {
        254
    } else {
        super::active::CAPACITY
    }
}

#[derive(Default)]
pub struct Selection {
    deadline: u32,
}

impl Selection {
    pub const fn new() -> Self {
        Self { deadline: 0 }
    }
    pub fn due(&mut self, now: u32) -> bool {
        if (now as i32) < (self.deadline as i32) {
            return false;
        }
        self.deadline = now.wrapping_add(300);
        true
    }
}

pub fn select(
    r: Records<'_>,
    split: bool,
    events: &mut impl Events,
    mut due: impl FnMut(u32) -> bool,
) {
    r.active().set_limit(capacity(r, split));
    let guide = r.u32(GUIDE);
    let first = Center::of(r, if guide != 0 { guide } else { r.player_key(0) });
    let second = (split && guide == 0).then(|| Center::of(r, r.player_key(1)));

    // Overflow restarts only the slot count. Sound changes from earlier
    // passes persist. The closest periodic script wins across *all* passes.
    let mut best = None;
    let mut closest = 0x40000000;
    let mut periodic = false;
    let mut radius = 0x38000;
    loop {
        periodic |= due(r.u32(CLOCK));
        let mut count = 0u32;
        let mut full = false;
        for actor in roster(r) {
            if actor.id(r) == 0 {
                continue;
            }
            let pos = Center::of(r, actor.key());
            let mut distance = pos.distance(first);
            if distance >= NEAR
                && let Some(other) = second
            {
                // In the near zone the first player has priority even if
                // the second player is closer.
                distance = distance.min(pos.distance(other));
            }
            let flags = admission(actor.flags(r), distance, radius);
            actor.set_flags(r, flags);
            if flags & SELECTED == 0 {
                sound(r, events, actor, false);
                continue;
            }
            let nearby = distance < NEAR;
            if nearby
                && periodic
                && flags & PERIODIC != 0
                && actor.class(r) != CAPTURE
                && distance < closest
            {
                best = Some(actor);
                closest = distance;
            }
            sound(r, events, actor, nearby);
            // The sound callback can change the limit or the next link.
            if count as i32 >= r.active().limit() {
                full = true;
                break;
            }
            r.active().set(count, Some(actor));
            count += 1;
        }
        radius -= 0x4000;
        if full && radius > 0x20000 {
            continue;
        }
        r.active().set_count(count);
        break;
    }
    if let Some(actor) = best {
        let program = r.u32(actor.key() + fields::EVENT_SCRIPT);
        if program != 0 && r.u8(program) != 0 {
            events.run(r, actor, program, actor.health(r) < 0);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::actors::HEAD;
    use crate::records::fixture;

    const A: u32 = 0x500100;
    const B: u32 = A + 0x100;
    const C: u32 = B + 0x100;
    const PROGRAM: u32 = 0x500500;

    struct Observer<'a> {
        r: Records<'a>,
        stops: u32,
        starts: u32,
        moves: u32,
        selected: Option<u32>,
    }

    impl Events for Observer<'_> {
        fn start(&mut self, sound: u8, id: u32, pos: Center) -> i8 {
            assert_eq!((sound, id, pos.x, pos.z), (7, 1, 1, 2));
            self.starts += 1;
            // Keep a change made by a synchronous callback, including
            // the link to the next actor. Don't load that link early.
            self.r.set_u32(A, C);
            self.r.set_u32(A + 36, self.r.u32(A + 36) | 0x80);
            6
        }
        fn stop(&mut self, voice: i8) {
            assert_eq!(voice, 6);
            self.stops += 1;
        }
        fn update(&mut self, voice: i8, _: Center) {
            assert_eq!(voice, 6);
            self.moves += 1;
        }
        fn run(&mut self, _: Records<'_>, actor: Actor, script: u32, dying: bool) {
            assert_eq!((script, dying), (PROGRAM, true));
            self.selected = Some(actor.key());
        }
    }

    #[test]
    fn use_live_links_and_emit_one_event_after_publishing() {
        fixture(0x500000, 0x20000, |r| {
            let session = 0x500700;
            r.set_u32(SESSION, session);
            r.set_u32(session + 12, 2);
            r.set_u32(HEAD, A);
            r.set_u32(A, B);
            r.set_player(0, 0x500800);
            for (i, key) in [A, B, C].into_iter().enumerate() {
                r.set_u32(key + 8, i as u32 + 1);
                r.set_u32(key + 36, PERIODIC | HIT);
                r.set_u32(key + 156, PROGRAM);
            }
            r.set_u8(PROGRAM, 1);
            r.set_u8(A + 33, 7);
            r.set_u32(A + 80, 1);
            r.set_u32(A + 88, 2);
            r.set_u16(C + 28, 0xffff);
            let mut observer = Observer {
                r,
                stops: 0,
                starts: 0,
                moves: 0,
                selected: None,
            };
            let mut clock = Selection::default();
            select(r, false, &mut observer, |now| clock.due(now));
            assert_eq!(r.active().limit(), 300);
            assert_eq!(r.active().count(), 2);
            assert_eq!(r.active().get(1), Actor::at(C));
            assert_eq!(r.u32(A + 36), PERIODIC | 0x80 | CHANNEL_ACTIVE | SELECTED);
            assert_eq!(r.u32(B + 36), PERIODIC | HIT);
            assert_eq!(observer.selected.take(), Some(C));
            select(r, false, &mut observer, |now| clock.due(now));
            assert_eq!(observer.selected, None);
            r.set_u32(A + 80, 0x38000);
            select(r, false, &mut observer, |now| clock.due(now));
            assert_eq!(r.u32(A + 36), PERIODIC | 0x80);
            assert_eq!((observer.starts, observer.moves, observer.stops), (1, 1, 1));
        });
    }

    #[test]
    fn wrapped_deadlines_and_truncated_diagonals() {
        let mut clock = Selection {
            deadline: u32::MAX - 5,
        };
        assert!(!clock.due(u32::MAX - 6));
        assert!(clock.due(u32::MAX - 5));
        assert_eq!(clock.deadline, 294);
        let center = Center { x: 0, z: 0 };
        assert_eq!(center.distance(Center { x: 5, z: 3 }), 7);
        assert_eq!(
            center.distance(Center {
                x: 0x80000000,
                z: 0
            }),
            -0x40000000
        );
    }

    #[test]
    fn exact_boundary_on_all_six_passes() {
        for step in 0..6 {
            let radius = 0x38000 - step * 0x4000;
            for flags in [0, 0x22000000, u32::MAX, 0x00400008, 0x82600000] {
                for d in radius - 1..=radius + 1 {
                    let expected = if flags & 8 != 0 || d < radius {
                        (flags | 0x20000000) & 0xfdffffff
                    } else {
                        flags & 0xdfffffff
                    };
                    assert_eq!(admission(flags, d, radius), expected);
                }
            }
        }
        assert_eq!(admission(0, i32::MIN, 0), SELECTED);
        assert_eq!(admission(0, 1, -1), 0);
    }

    #[test]
    fn session_mode_and_player_count_define_capacity() {
        fixture(0x500000, 0x20000, |r| {
            let session = 0x500100;
            r.set_u32(SESSION, session);
            for mode in 0..4 {
                r.set_u32(session + 92, mode);
                for players in 0..4 {
                    r.set_u32(session + 12, players);
                    assert_eq!(
                        capacity(r, false),
                        if mode == 1 {
                            254
                        } else if players == 2 {
                            300
                        } else {
                            200
                        }
                    );
                    assert_eq!(
                        capacity(r, true),
                        if mode == 1 || players == 2 { 254 } else { 200 }
                    );
                }
            }
        });
    }

    #[test]
    fn signed_distance_matches_region_grid() {
        let origin = Center { x: 0, z: 0 };
        for x in -128i32..=128 {
            for z in -128i32..=128 {
                let (dx, dz) = (x.abs(), z.abs());
                let d = Center {
                    x: x as u32,
                    z: z as u32,
                }
                .distance(origin);
                assert_eq!(d, dx + dz - dx.min(dz) / 2);
            }
        }
    }
}
