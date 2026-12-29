//! Both players see the same simulation. A tactical map can replace a
//! single view while the other player keeps moving. Only a local campaign
//! pauses both players when either map is open.
use crate::actors::SESSION_MODE as MODE;
use crate::actors::fields::{FLAGS, POSITION};
use crate::actors::pilots::ACTIONS;
use crate::{
    actors::{SESSION, pilots::BLOCK},
    camera,
    records::Records,
};

pub mod fade;
pub mod scene;
use crate::actors::PLAYER_COUNT;
use crate::mission::level::ROLE as LOCAL_ROLE;
use crate::mission::phase::{PHASE, PLAY};
const SESSION_PLAYERS: u32 = 12;
const MAP_CENTER: u32 = 772;
const OPEN: u32 = 784;
const GATE: u32 = 786;
const SPEED_Z: u32 = 788;
const SPEED_X: u32 = 790;
const LATCH: u32 = 796;
const END_GUARD: u32 = 0x01000000;

fn body(r: Records<'_>, slot: u32) -> u32 {
    r.player_key(slot)
}
fn pilot(r: Records<'_>, body: u32) -> u32 {
    r.u32(body + BLOCK)
}

fn toggle(r: Records<'_>, slot: u32, split: bool, sound: &mut impl FnMut(u32)) {
    let actor = body(r, slot);
    let mut player = pilot(r, actor);
    camera::latch(r, r.u32(player + ACTIONS), player + LATCH);
    if split {
        player = pilot(r, actor);
    }
    if r.u32(player + LATCH + 4) != 0 || r.u32(PHASE) != PLAY || r.u8(player + GATE) != 255 {
        return;
    }
    if !split {
        sound(body(r, 0));
    }
    r.set_u16(player + SPEED_X, 0);
    r.set_u16(player + SPEED_Z, 0);
    let origin = if split { actor } else { body(r, 0) };
    for offset in [0, 4, 8] {
        r.set_u32(
            player + MAP_CENTER + offset,
            r.u32(origin + POSITION + offset),
        );
    }
    let open = r.u8(player + OPEN) == 0;
    r.set_u8(player + OPEN, open.into());
    if split {
        let session = r.u32(SESSION);
        if !open || (r.u32(session + MODE) == 1 && r.u32(session + SESSION_PLAYERS) == 2) {
            sound(actor);
        }
    }
}

fn visible(r: Records<'_>, slot: u32) -> bool {
    let actor = body(r, slot);
    r.u32(actor + FLAGS) & END_GUARD == 0 && r.u8(pilot(r, actor) + OPEN) != 0
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Views {
    pub split: bool,
    pub maps: u32,
    pub hold: bool,
}
impl Views {
    pub fn sample(r: Records<'_>, mut sound: impl FnMut(u32)) -> Self {
        let split = r.u32(PLAYER_COUNT) != 1;
        toggle(r, 0, split, &mut sound);
        if split {
            toggle(r, 1, true, &mut sound);
        }
        let mut maps = u32::from(visible(r, 0));
        if split {
            maps |= u32::from(visible(r, 1)) << 1;
        }
        let hold = maps != 0
            && (!split || (r.u32(r.u32(SESSION) + MODE) == 0 && (r.u32(LOCAL_ROLE) as i32) < 0));
        Self { split, maps, hold }
    }

    /// The submitted views can change the session or the actor. Resolve
    /// the sound's owner from the live roster after the last submission.
    pub fn pause_owner(self, r: Records<'_>) -> u32 {
        let second = self.split
            && if r.u32(r.u32(SESSION) + MODE) != 0 {
                r.u8(pilot(r, body(r, 0)) + GATE) != 0
            } else {
                self.maps & 1 == 0
            };
        body(r, second.into())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{input::Actions, records::fixture};
    const FIRST: u32 = 0x512000;
    const SECOND: u32 = 0x513000;
    fn install(r: Records<'_>) {
        r.set_u32(PHASE, PLAY);
        r.set_u32(SESSION, 0x514000);
        r.set_u32(PLAYER_COUNT, 2);
        r.set_u32(LOCAL_ROLE, u32::MAX);
        for (i, actor) in [(0, FIRST), (1, SECOND)] {
            let block = actor + 256;
            r.set_player(i, actor);
            r.set_u32(actor + BLOCK, block);
            r.set_u32(actor + POSITION, 123 + i);
            r.set_u32(block + LATCH, Actions::MAP);
            r.set_u32(block + LATCH + 4, 2);
            r.set_u8(block + GATE, 255);
        }
    }
    #[test]
    fn held_second_map_uses_live_owner_and_does_not_repeat_the_toggle() {
        fixture(0x510000, 65536, |r| {
            install(r);
            let player = SECOND + 256;
            r.set_u32(player + ACTIONS, Actions::MAP);
            r.set_u16(player + SPEED_X, 128);
            let views = Views::sample(r, |_| {
                panic!("opening a local split map plays after submission")
            });
            assert_eq!(
                views,
                Views {
                    split: true,
                    maps: 2,
                    hold: true
                }
            );
            assert_eq!(r.u16(player + SPEED_X), 0);
            assert_eq!(r.u32(player + MAP_CENTER), 124);
            assert_eq!(Views::sample(r, |_| panic!()), views);
            assert_eq!(views.pause_owner(r), SECOND);
            r.set_player(1, FIRST);
            assert_eq!(views.pause_owner(r), FIRST);
        });
    }
    #[test]
    fn assault_maps_leave_the_world_live_and_a_dying_body_cannot_show_a_map() {
        fixture(0x510000, 65536, |r| {
            install(r);
            let session = r.u32(SESSION);
            r.set_u32(session + MODE, 1);
            r.set_u32(session + SESSION_PLAYERS, 2);
            r.set_u32(FIRST + 256 + ACTIONS, Actions::MAP);
            let mut cue = None;
            let views = Views::sample(r, |actor| cue = Some(actor));
            assert_eq!(cue, Some(FIRST));
            assert_eq!(
                views,
                Views {
                    split: true,
                    maps: 1,
                    hold: false
                }
            );
            r.set_u32(FIRST + FLAGS, END_GUARD);
            assert_eq!(Views::sample(r, |_| panic!()).maps, 0);
        });
    }
    #[test]
    fn single_player_centers_after_the_sound_callback() {
        fixture(0x510000, 65536, |r| {
            install(r);
            r.set_u32(PLAYER_COUNT, 1);
            r.set_u32(FIRST + 256 + ACTIONS, Actions::MAP);
            let views = Views::sample(r, |actor| {
                assert_eq!(actor, FIRST);
                r.set_u32(actor + POSITION, 4321);
            });
            assert_eq!(
                views,
                Views {
                    split: false,
                    maps: 1,
                    hold: true
                }
            );
            assert_eq!(r.u32(FIRST + 256 + MAP_CENTER), 4321);
        });
    }
}
