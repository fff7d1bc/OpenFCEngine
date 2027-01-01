//! A single roster scan can lead from defense through escort to patrol.
//! Choose the course and aim before purchasing any reinforcements.
use super::{
    Aircraft, CADENCE, DEFEND, ESCORT, FIRST_GUN, GOAL, HOME, LEVEL, MODE, MOVEMENT, NORMAL,
    OTHER_TEAM, PATROL, POSITION, RETURNING, SAVED_ID, SECOND_GUN, TARGET, range,
};
use crate::{
    actors::{Actor, pilots, roster},
    geometry::{product, root_q16},
    weapons::cadence,
};

mod orders;
mod scan;
use scan::{Choice, Choice::*, Rank, Survey};

const CPU_MODE: u32 = 156;
const HOME_TURRET_QUOTA: i32 = 10;
const ESCORT_TANK_RANGE: i32 = 0x68000;
const ESCORT_DREADNOUGHT_RANGE: i32 = 0x78000;

impl Aircraft<'_> {
    fn change_mode(self, mode: u8) {
        self.r.set_u8(self.state() + MODE, mode);
        self.r.set_u32(self.session() + CPU_MODE, mode.into());
    }

    /// Keep a previous generation if the same slot is selected again.
    /// The movement and weapon targets have separate identities.
    fn follow(self, target: Actor) {
        if self.course() != Some(target) {
            self.r.set_u32(self.key() + TARGET, target.key());
            self.r.set_u32(self.key() + SAVED_ID, target.id(self.r));
        }
        self.r.set_u8(self.key() + MOVEMENT, NORMAL);
    }

    fn fire_at(self, target: Actor) {
        if self.aim() == Some(target) {
            return;
        }
        let r = self.r;
        let main = self.key() + CADENCE;
        // Publish the second controller first. The links can alias and
        // each controller copies the value its predecessor just stored.
        r.set_u32(self.state() + SECOND_GUN + cadence::TARGET, target.key());
        r.set_u32(self.state() + FIRST_GUN + cadence::TARGET, target.key());
        let owner = self.state();
        r.set_u32(main + cadence::TARGET, target.key());
        let id = cadence::TARGET_ID;
        r.set_u32(owner + SECOND_GUN + id, target.id(r));
        let owner = self.state();
        r.set_u32(owner + FIRST_GUN + id, r.u32(owner + SECOND_GUN + id));
        r.set_u32(main + id, r.u32(self.state() + FIRST_GUN + id));
    }

    /// Resume automatic acquisition without clearing an existing aim.
    pub fn resume_aim(self) {
        let r = self.r;
        let main = self.key() + CADENCE;
        let delay = cadence::COUNTDOWN;
        r.set_u16(
            self.state() + SECOND_GUN + delay,
            r.u16(main + cadence::PERIOD),
        );
        let owner = self.state();
        r.set_u16(owner + FIRST_GUN + delay, r.u16(owner + SECOND_GUN + delay));
        let owner = self.state();
        let selector = r.u8(main + cadence::FIELD);
        r.set_u16(main + delay, r.u16(owner + FIRST_GUN + delay));
        if selector == 4 {
            return;
        }
        r.set_u8(owner + SECOND_GUN + cadence::FIELD, 4);
        r.set_u8(self.state() + FIRST_GUN + cadence::FIELD, 4);
        let owner = self.state();
        r.set_u8(main + cadence::FIELD, 4);
        let team = cadence::VALUE;
        r.set_u16(owner + SECOND_GUN + team, r.u8(owner + OTHER_TEAM).into());
        let owner = self.state();
        r.set_u16(owner + FIRST_GUN + team, r.u16(owner + SECOND_GUN + team));
        r.set_u16(main + team, r.u16(self.state() + FIRST_GUN + team));
    }

    pub fn refresh_goal(self) {
        let r = self.r;
        let owner = self.state();
        let mode = r.u8(owner + MODE);
        if mode > DEFEND {
            return;
        }
        for axis in [0, 4, 8] {
            let value = match mode {
                DEFEND => r.u32(owner + HOME + axis),
                ESCORT => r.u32(owner + axis),
                _ => {
                    let home = r.u32(owner + HOME + axis) as i32;
                    let origin = r.u32(owner + axis) as i32;
                    home.wrapping_add(origin.wrapping_sub(home) >> 1) as u32
                }
            };
            r.set_u32(self.key() + GOAL + axis, value);
        }
        if mode == ESCORT {
            self.event(1);
        }
    }

    fn in_range(self, target: Rank, weighted: bool) -> bool {
        let r = self.r;
        let delta = |axis| {
            r.u32(target.actor.key() + POSITION + axis)
                .wrapping_sub(r.u32(self.key() + POSITION + axis)) as i32
        };
        // Heavy aircraft compare their difficulty-adjusted priority.
        // Every other aim compares the full two-axis root.
        let distance = if weighted {
            target.score
        } else {
            let x = delta(0);
            let z = delta(8);
            root_q16(product(x, x).wrapping_add(product(z, z)) as u32) as i32
        };
        let reach = r.u16(self.key() + CADENCE + cadence::RANGE) as i16;
        distance < i32::from(reach) << 4
    }

    fn protect(self, scan: &Survey) {
        if self.mode() != DEFEND {
            return;
        }
        // A tie at home favors the Dreadnought.
        let target = match (scan[HomeDreadnought], scan[HomeTank]) {
            (Some(d), Some(t)) => Some(if d.score <= t.score { d } else { t }),
            (d, t) => d.or(t),
        };
        if let Some(target) = target {
            if self.aim() != Some(target.actor) && self.in_range(target, false) {
                self.fire_at(target.actor);
            }
            if self.course() != Some(target.actor) {
                self.follow(target.actor);
            }
        } else if scan.home_turrets < HOME_TURRET_QUOTA {
            if let Some(player) =
                Actor::at(self.r.player_key(0)).filter(|&p| self.course() != Some(p))
            {
                self.follow(player);
            }
        } else {
            self.change_mode(PATROL);
        }
    }

    fn escort(self, scan: &Survey) {
        let mode = self.mode();
        if mode == DEFEND {
            return;
        }
        if mode != ESCORT && scan.escort_weight >= 2 {
            self.change_mode(ESCORT);
        }
        if self.mode() != ESCORT {
            return;
        }
        // The outer edge counts in the scan, but cannot start an escort.
        if let Some(friend) = scan[AlliedDreadnought].filter(|d| d.score < ESCORT_DREADNOUGHT_RANGE)
        {
            if self.course() == Some(friend.actor) {
                return;
            }
            let target = scan[NeutralPost]
                .filter(|t| self.aim().is_none() && t.score < 0x10000)
                .map_or(friend.actor, |t| t.actor);
            if self.course() != Some(target) {
                self.follow(target);
            }
        } else if let Some(friend) = scan[AlliedTank].filter(|t| t.score < ESCORT_TANK_RANGE) {
            if self.course() != Some(friend.actor) {
                self.resume_aim();
                self.follow(friend.actor);
            }
        } else {
            self.change_mode(PATROL);
        }
    }

    fn patrol(self, scan: &Survey) {
        if self.mode() != PATROL {
            return;
        }
        if let Some((kind, target)) = scan.pursuit(self.r) {
            if !matches!(kind, NeutralPost | EnemyPost)
                && self.aim() != Some(target.actor)
                && self.in_range(target, kind == HeavyAircraft)
            {
                self.fire_at(target.actor);
            }
            if self.course() != Some(target.actor) {
                self.follow(target.actor);
                if kind == Player {
                    self.event(3);
                }
            }
        } else if self.r.u8(self.key() + MOVEMENT) != RETURNING {
            self.r.set_u8(self.key() + MOVEMENT, RETURNING);
            self.refresh_goal();
        }
        // A nearby player can attract fire without changing the course.
        if let Some(player) = scan[Player]
            && !scan.keep_aim(self.aim())
            && self.in_range(player, false)
        {
            self.fire_at(player.actor);
            self.event(2);
        }
    }

    pub fn decide(self, draw: impl Fn() -> u32) {
        #[cfg(all(feature = "module-tests", not(test)))]
        crate::module_tests::flight::decision(self.actor, false);
        let mut scan = Survey::default();
        for actor in roster(self.r) {
            scan.inspect(self, actor, &draw);
        }
        // A draw during the scan can change the mode. Each pass below
        // can also hand control to the next one in this same decision.
        let mode_after_scan = self.mode();
        if mode_after_scan != DEFEND
            && (scan[HomeDreadnought].is_some()
                || scan[HomeTank].is_some()
                || (mode_after_scan != ESCORT && scan.home_turrets < HOME_TURRET_QUOTA))
        {
            self.change_mode(DEFEND);
        }
        self.protect(&scan);
        self.escort(&scan);
        self.patrol(&scan);
        if self.mode() != mode_after_scan {
            self.refresh_goal();
        }
        if self.aim().is_none() && self.r.u8(self.key() + CADENCE + cadence::FIELD) != 4 {
            self.resume_aim();
        }
        self.place_orders(&scan, draw);
        #[cfg(all(feature = "module-tests", not(test)))]
        crate::module_tests::flight::decision(self.actor, true);
    }
}

#[cfg(test)]
mod tests;
