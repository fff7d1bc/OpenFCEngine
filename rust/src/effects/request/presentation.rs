//! Range admission uses folded distance. Camera shake, flashes and local
//! cue selection use the three-axis approximation instead.
use super::{
    ATTACHMENT, Actor, CENTERS, CUE, DEFINITION, Events, PENDING, POLICY, Records, Vec3, World,
    control, distance3, folded_length, vector,
};
use crate::{
    actors::fields::POSITION,
    contacts::ORIGIN,
    effects::{POSE_ORIGIN, links, proximity::PLAYER_COUNT},
};

#[derive(Clone, Copy)]
pub enum Origin {
    Shared(u32),
    Local(Vec3),
}

fn within(distance: i32) -> bool {
    distance < 0x20000
}
fn listeners(first: i32, second: i32) -> bool {
    first < second && within(first)
}
fn local(id: u8) -> bool {
    matches!(id, 0x3d..=0x44 | 0x64..=0x76)
}

fn delta(point: Vec3, center: Vec3) -> Vec3 {
    core::array::from_fn(|i| point[i].wrapping_sub(center[i]))
}

pub fn center(r: Records<'_>, player: u32) -> Vec3 {
    let view = CENTERS + 8 * player;
    [r.u32(view + 4) as i32, 0, r.u32(view) as i32]
}

impl Origin {
    pub fn sample(self, r: Records<'_>) -> Vec3 {
        match self {
            Self::Shared(key) => vector(r, key),
            Self::Local(point) => point,
        }
    }

    pub(super) fn eligible(self, r: Records<'_>, bank: u32, id: u8) -> bool {
        if r.u8(control(bank, id)) & 5 != 0 {
            return true;
        }
        (0..r.u32(PLAYER_COUNT) as i32)
            .any(|i| within(folded_length(delta(self.sample(r), center(r, i as u32)))))
    }
}

fn flash_power(distance: i32) -> u16 {
    if distance < 0x6000 {
        return 360;
    }
    (360 - ((distance - 0x6000) >> 8)).max(0) as u16
}

/// Each pilot has a separate flash, even when only one view is displayed.
pub fn flash(r: Records<'_>, origin: Origin) {
    use crate::mission::flow::FLASH;
    for i in 0..r.u32(PLAYER_COUNT) as i32 {
        let actor = r.player_key(i as u32);
        let range = distance3(delta(origin.sample(r), vector(r, actor + POSITION)));
        r.set_u16(FLASH + 2 * i as u32, flash_power(range));
    }
}

impl<H: Events> World<'_, H> {
    pub(super) fn birth(&self, owner: u32, origin: Origin) {
        let r = self.r;
        let policy = r.u16(owner + POLICY);
        if policy & 0x2010 != 0 {
            let amount = if policy & 0x2000 != 0 { 1000 } else { 300 };
            for slot in 0..2 {
                if slot != 0 && r.u32(PLAYER_COUNT) as i32 <= 1 {
                    break;
                }
                let actor = Actor::at(r.player_key(slot)).expect("camera player");
                let distance = distance3(delta(actor.position(r), origin.sample(r)));
                if within(distance.wrapping_abs()) {
                    self.host.shake(actor, amount);
                }
            }
        }
        if r.u8(owner + POLICY) & 32 != 0 {
            flash(r, origin);
        }
        let def = r.u32(owner + DEFINITION);
        let power = r.u16(def + 46);
        if power != 0 {
            let radius = r.u16(def + 48) as i16;
            if radius > 0 {
                self.host.damage(origin, power, radius, r.u32(PENDING));
            } else {
                self.host.dispatch(owner, 9, H::Data::default());
            }
        }
    }

    pub(super) fn play_cue(&self, owner: u32, id: u8) {
        let r = self.r;
        let cue = r.u8(owner + CUE);
        if cue == 0 {
            return;
        }
        let link = r.u32(owner + ATTACHMENT);
        let source = links::model(r, link);
        let point = vector(
            r,
            if source == 0 {
                owner + POSE_ORIGIN
            } else {
                source + ORIGIN
            },
        );
        if !local(id) {
            self.host.sound_point(cue, point);
            return;
        }
        let actor = r.player_key(0);
        let first = distance3(delta(point, vector(r, actor + POSITION)));
        // In split screen, only a strict lead by player one is audible.
        let play = if r.u32(PLAYER_COUNT) as i32 > 1 {
            let other = r.player_key(1);
            listeners(first, distance3(delta(point, vector(r, other + POSITION))))
        } else {
            within(first)
        };
        if play {
            self.host.sound_event(cue, actor);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn local_cues_fall_silent_on_ties_or_player_two_leads() {
        for id in 0..=u8::MAX {
            assert_eq!(
                local(id),
                (61..=68).contains(&id) || (100..=118).contains(&id)
            );
        }
        assert!(listeners(3, 4));
        assert!(!listeners(3, 3));
        assert!(!listeners(4, 3));
        assert!(!listeners(0x20000, 0x22000));
        assert!(listeners(0x1ffff, 0x20000));
        assert!(within(-1));
    }
    #[test]
    fn flash_falls_off_in_complete_steps() {
        for (range, value) in [
            (-1, 360),
            (0x6000, 360),
            (0x60ff, 360),
            (0x6100, 359),
            (0x1c700, 1),
            (0x1c800, 0),
        ] {
            assert_eq!(flash_power(range), value);
        }
    }

    #[test]
    fn flash_reaches_each_pilot_by_distance_in_split_and_focused_views() {
        use crate::{mission::flow::FLASH, records::fixture};
        fixture(0x480000, 0xa0000, |r| {
            let (red, blue) = (0x500000, 0x501000);
            r.set_u32(PLAYER_COUNT, 2);
            r.set_player(0, red);
            r.set_player(1, blue);
            r.set_u32(blue + POSITION, 0xf000);
            let levels = || (r.u16(FLASH), r.u16(FLASH + 2));
            for focus in [None, Some(0), Some(1)] {
                r.set_local(focus, focus);
                flash(r, Origin::Local([0, 0, 0]));
                assert_eq!(levels(), (360, 216));
                flash(r, Origin::Local([0x21000, 0, 0]));
                assert_eq!(levels(), (0, 168));
            }
        });
    }
}
