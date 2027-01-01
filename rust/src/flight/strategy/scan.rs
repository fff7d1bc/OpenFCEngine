//! Each category keeps its lowest score for one decision. Ties keep the
//! first actor in roster order. A later neutral post can raise that score.
use super::{
    Actor, Aircraft, ESCORT_DREADNOUGHT_RANGE, ESCORT_TANK_RANGE, HOME, LEVEL, OTHER_TEAM,
    POSITION, pilots, range,
};
use crate::actors::class::{AIRCRAFT, ANIMATED, CAPTURE, PLAYER, SQUAD, TURRET};
use crate::records::Records;
use core::ops::Index;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(super) enum Choice {
    AlliedTank,
    AlliedDreadnought,
    AlliedHeavyAircraft,
    HomeTank,
    HomeDreadnought,
    Player,
    EnemyTank,
    EnemyDreadnought,
    LightAircraft,
    HeavyAircraft,
    EnemyPost,
    NeutralPost,
}
use Choice::*;

#[derive(Clone, Copy)]
pub(super) struct Rank {
    pub actor: Actor,
    pub score: i32,
}

#[derive(Default)]
pub(super) struct Survey {
    ranks: [Option<Rank>; NeutralPost as usize + 1],
    pub home_turrets: i32,
    pub escort_weight: i32,
}

impl Index<Choice> for Survey {
    type Output = Option<Rank>;
    fn index(&self, choice: Choice) -> &Self::Output {
        &self.ranks[choice as usize]
    }
}

impl Survey {
    fn improve(&mut self, choice: Choice, actor: Actor, score: i32) -> bool {
        if self[choice].is_some_and(|rank| rank.score <= score) {
            return false;
        }
        self.ranks[choice as usize] = Some(Rank { actor, score });
        true
    }

    pub fn inspect(&mut self, captain: Aircraft<'_>, actor: Actor, draw: &impl Fn() -> u32) {
        let r = captain.r;
        if actor.id(r) == 0 {
            return;
        }
        let kind = actor.class(r);
        if !matches!(
            kind,
            PLAYER | ANIMATED | TURRET | AIRCRAFT | SQUAD | CAPTURE
        ) {
            return;
        }
        let side = actor.team(r);
        let state = captain.state();
        let enemy = side == r.u8(state + OTHER_TEAM);
        // This comparison includes accumulated impact channels. For example,
        // an aircraft with a damage byte of 0x12 counts as heavy.
        let heavy = kind == AIRCRAFT && actor.damage_byte(r) >= 10;
        let allied = side == captain.team();
        let neutral_post = kind == CAPTURE && !allied && !enemy;
        if !enemy && !neutral_post && kind != TURRET {
            if !allied {
                return;
            }
            let score = range(r, actor, state);
            let (choice, weight) = match kind {
                ANIMATED if score <= ESCORT_TANK_RANGE => (AlliedTank, 1),
                SQUAD if score <= ESCORT_DREADNOUGHT_RANGE => (AlliedDreadnought, 10),
                AIRCRAFT if heavy => (AlliedHeavyAircraft, 0),
                _ => return,
            };
            // Every improvement counts, even when a later ally wins.
            if self.improve(choice, actor, score) {
                self.escort_weight = self.escort_weight.wrapping_add(weight);
            }
            return;
        }

        // An enemy can rank twice. Defense measures from home, pursuit
        // from the captain's current position with a difficulty penalty.
        if matches!(kind, ANIMATED | TURRET | SQUAD) {
            let distance = range(r, actor, state + HOME);
            match kind {
                ANIMATED if distance <= 0x80000 => {
                    self.improve(HomeTank, actor, distance);
                }
                SQUAD if distance <= 0x90000 => {
                    self.improve(HomeDreadnought, actor, distance);
                }
                TURRET if allied && distance < 0x200000 => {
                    self.home_turrets = self.home_turrets.wrapping_add(1);
                }
                _ => {}
            }
        }
        let penalty = 9i32.wrapping_sub(captain.amount(LEVEL)) << 12;
        let score = range(r, actor, captain.key() + POSITION).wrapping_add(penalty);
        let choice = match kind {
            PLAYER => {
                if self[Player].is_some_and(|incumbent| incumbent.score <= score) {
                    return;
                }
                let player = r.u32(actor.key() + pilots::BLOCK);
                if pilots::blinking(r, player) || pilots::shielded(r, player) {
                    return;
                }
                Player
            }
            ANIMATED => EnemyTank,
            SQUAD => EnemyDreadnought,
            AIRCRAFT if heavy => HeavyAircraft,
            AIRCRAFT => LightAircraft,
            CAPTURE if enemy => EnemyPost,
            CAPTURE if neutral_post => {
                // Spend the first draw too. An incumbent keeps the
                // adjustment even when this challenger loses.
                let adjustment = (draw() & 0x3fff) as i32;
                if let Some(rank) = &mut self.ranks[NeutralPost as usize] {
                    rank.score = rank.score.wrapping_add(adjustment);
                }
                NeutralPost
            }
            _ => return,
        };
        self.improve(choice, actor, score);
    }

    /// The first qualifying rank wins, even if a later enemy is closer.
    /// A turret can still become the destination outside every cutoff.
    pub fn pursuit(&self, r: Records<'_>) -> Option<(Choice, Rank)> {
        for (choice, limit) in [
            (Player, 0x50000),
            (EnemyDreadnought, 0x50000),
            (EnemyTank, 0x40000),
            (NeutralPost, 0x60000),
            (LightAircraft, 0x30000),
            (EnemyPost, 0x50000),
            (HeavyAircraft, 0x30000),
        ] {
            let Some(target) = self[choice].filter(|rank| rank.score < limit) else {
                continue;
            };
            if choice == Player {
                // This gate affects pursuit only. The same player can
                // still draw fire. Round down first, so 25 of 101 fails.
                let health = target.actor.health(r);
                let quarter = target.actor.max_health(r) >> 2;
                if health >= quarter {
                    continue;
                }
            }
            return Some((choice, target));
        }
        [NeutralPost, EnemyPost]
            .into_iter()
            .find_map(|choice| self[choice].map(|rank| (choice, rank)))
    }

    pub fn keep_aim(&self, aim: Option<Actor>) -> bool {
        aim.is_some()
            && [Player, EnemyDreadnought, EnemyTank]
                .into_iter()
                .any(|choice| self[choice].map(|target| target.actor) == aim)
    }
}
