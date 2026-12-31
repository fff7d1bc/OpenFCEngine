//! The captain can leave combat to heal, land after a fatal hit, or
//! resume patrol after the reset timer. Only new routes delay strategy.
use super::{
    Actor, Aircraft, Airspace, COUNTDOWN, DEFEND, ESCORT, FIRST_GUN, GOAL, HOME, LEVEL, METER,
    MODE, MOVEMENT, MOVEMENT_TIMER, NORMAL, ORIGIN, PATROL, POSITION, RETURNING, RISING,
    SAVED_MOVEMENT, SAVED_SPEED, SAVED_STEERING, SECOND_GUN, SPEED, STEERING, THRESHOLD, countdown,
    range, vector, vitals,
};
use crate::actors::{
    CLOCK, DELTA,
    fields::{HEALTH, MAX_HEALTH},
    pickups, pilots, roster,
};
use crate::mission::assault::{Counter, Scorecard};

#[derive(Debug, PartialEq, Eq)]
enum Recovery {
    Continue,
    Redirect,
    Heal,
}

fn threshold_for(mode: u8, value: i16) -> i16 {
    if matches!(mode, ESCORT | DEFEND) {
        value >> 1
    } else {
        value
    }
}

fn cooldown(level: u32, mode: u8, draw: u32) -> u16 {
    let base = 848u32.wrapping_sub(level.wrapping_mul(80));
    let ticks = if mode == DEFEND {
        base.wrapping_sub(draw & 31)
    } else {
        base.wrapping_add(draw & 255)
    };
    ticks as u16
}

impl Aircraft<'_> {
    pub(super) fn threshold(self, state: u32, draw: u32) {
        let half = self.half(MAX_HEALTH) >> 1;
        self.r
            .set_u16(state + THRESHOLD, (half - (draw & 63) as i32) as u16);
    }

    fn reroll_threshold(self, world: &impl Airspace) {
        let draw = world.draw();
        self.threshold(self.state(), draw);
    }

    fn restore_motion(self) {
        let state = self.state();
        self.r
            .set_u32(self.key() + SPEED, self.r.u32(state + SAVED_SPEED));
        self.r
            .set_u16(self.key() + STEERING, self.r.u16(state + SAVED_STEERING));
    }

    fn refresh_injury(self, previous: i32) {
        if self.actor.effect_group(self.r).is_some() {
            vitals::injury(self.r, self.actor, previous);
        }
    }

    pub fn restore(self, world: &impl Airspace) {
        let (r, a) = (self.r, self.key());
        let previous = self.half(HEALTH);
        r.set_u16(a + HEALTH, r.u16(a + MAX_HEALTH));
        self.refresh_injury(previous);
        self.reroll_threshold(world);
        r.set_u8(a + MOVEMENT, NORMAL);
        self.refresh_goal();
        r.set_u16(self.state() + COUNTDOWN, 0);
        self.restore_motion();
        self.event(4);
    }

    /// The first return boosts speed once. Later redirects only adjust
    /// steering and destination. Each pickup tie goes to the first in the list.
    fn recover(self, world: &impl Airspace) -> Recovery {
        let (r, a) = (self.r, self.key());
        let home = self.state() + HOME;
        let distance = range(r, self.actor, home);
        if distance < 0x4000 {
            return Recovery::Heal;
        }
        match self.movement() {
            NORMAL => {
                self.store(GOAL, vector(r, home));
                r.set_u8(a + MOVEMENT, RETURNING);
                let speed = self.word(SPEED);
                let shift = (4 - (self.amount(LEVEL) >> 2)) & 31;
                r.set_u32(a + SPEED, speed.wrapping_add(speed >> shift) as u32);
                self.resume_aim();
                return Recovery::Redirect;
            }
            RETURNING => (),
            _ => return Recovery::Continue,
        }
        let nearest = roster(r)
            .filter(|item| {
                item.id(r) != 0
                    && item.class(r) == 16
                    && r.u32(item.key() + pickups::PAYLOAD) & pickups::HEALTH != 0
            })
            .map(|item| (item, range(r, self.actor, item.key() + POSITION)))
            .min_by_key(|&(_, gap)| gap);

        // A nearby pickup can sharpen steering even when home wins.
        if nearest.map_or(distance, |(_, gap)| gap) < 0x14000 {
            let saved = r.u16(self.state() + SAVED_STEERING);
            if r.u16(a + STEERING) == saved {
                r.set_u16(a + STEERING, saved.wrapping_mul(4));
            }
        }
        match nearest {
            Some((item, gap)) if gap < 0x1000 => {
                if r.u32(item.key() + pickups::PAYLOAD) & pickups::ONCE != 0 {
                    world.retire(item);
                }
                Recovery::Heal
            }
            Some((_, gap)) if gap >= distance => Recovery::Continue,
            target => {
                let goal = target.map_or(home, |(item, _)| item.key() + POSITION);
                self.store(GOAL, vector(r, goal));
                Recovery::Redirect
            }
        }
    }

    fn advance_strategy(self, world: &impl Airspace, elapsed: u32) {
        if countdown(self.r, self.state() + COUNTDOWN, elapsed) < 0 {
            // Capture difficulty and mode before the draw, then use the
            // live state link to publish the next interval.
            let delay = cooldown(self.field(LEVEL), self.mode(), world.draw());
            self.r.set_u16(self.state() + COUNTDOWN, delay);
            self.decide(|| world.draw());
        }
    }

    pub fn update_captain(self, world: &impl Airspace, elapsed: u32) {
        // The meter sees incoming health even on the tick a pickup heals us.
        self.r
            .set_u32(self.state() + METER + 4, self.half(HEALTH) as u32);
        let limit = threshold_for(self.mode(), self.r.u16(self.state() + THRESHOLD) as i16);
        let action = if self.actor.health(self.r) < limit {
            self.recover(world)
        } else {
            Recovery::Continue
        };
        if action == Recovery::Heal {
            self.restore(world);
        }
        if action != Recovery::Redirect {
            self.advance_strategy(world, elapsed);
        }
        // Each controller can replace the state link for the next one.
        for slot in [FIRST_GUN, SECOND_GUN] {
            world.service(self.state() + slot, elapsed, self.actor);
        }
        self.update(world, elapsed);
    }

    pub(super) fn land(self, world: &impl Airspace) {
        let (r, a) = (self.r, self.key());
        let periods = 14u16.wrapping_sub(r.u16(self.session() + LEVEL));
        r.set_u16(a + HEALTH, r.u16(a + MAX_HEALTH));
        r.set_u16(a + MOVEMENT_TIMER, periods.wrapping_mul(150));
        self.actor.set_flags(r, self.actor.flags(r) | 0x35);
        self.refresh_injury(0);
        let mask = self.actor.impact_channels(r);
        let selector = self.actor.effect_selector(r);
        r.set_u16(a + HEALTH, u16::MAX);
        world.impact(self.actor, selector, mask.into());
        let first = Scorecard::captain(self.state()).first_death();
        if r.u32(first) == 0 {
            r.set_u32(first, r.u32(CLOCK));
        }
        Scorecard::captain(self.state()).increment(r, Counter::Deaths);
        if let Some(source) = self.actor.killer(r)
            && let Some(player) = Actor::at(r.player_key(0))
            && source.number(r) & 0x3fff == player.number(r)
        {
            Scorecard::pilot(r.u32(player.key() + pilots::BLOCK)).increment(r, Counter::Kills);
        }
        let program = r.u32(a + 152);
        if program != 0 {
            world.script(self.actor, program);
        }
    }

    /// Death messages restart on zero. Pursuit and strategy wait for
    /// negative time instead. The incoming message carries no elapsed time.
    pub fn wait_for_restart(self, world: &impl Airspace) {
        if countdown(
            self.r,
            self.key() + MOVEMENT_TIMER,
            self.r.u16(DELTA).into(),
        ) <= 0
        {
            self.restart(world);
        }
    }

    pub fn restart(self, world: &impl Airspace) {
        let (r, a) = (self.r, self.key());
        r.set_u16(a + HEALTH, r.u16(a + MAX_HEALTH));
        self.reroll_threshold(world);
        self.actor.clear_impact_channels(r);
        self.restore_motion();
        r.set_u8(a + MOVEMENT, RISING);
        self.actor.set_flags(r, self.actor.flags(r) & 0xfdff_ffca);
        r.set_u16(self.state() + COUNTDOWN, 0);
        self.resume_aim();
        r.set_u8(self.state() + MODE, PATROL);
        self.refresh_goal();
        self.heading(world.draw());
        self.store(super::BANK, [0; 3]);
        self.store(POSITION, self.point(ORIGIN));
        r.set_u8(a + MOVEMENT, r.u8(self.state() + SAVED_MOVEMENT));
        self.event(9);
    }

    /// The impact message carries a full word. Only packet and contact
    /// sources supply the shorter actor number.
    pub fn mark_source(self, id: u32) {
        let player = self.r.player_key(0);
        if id == u32::from(self.r.u16(player + 20)) {
            self.event(5);
        }
    }
}

#[cfg(test)]
mod tests;
