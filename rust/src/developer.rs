//! Optional tools operate on the first local pilot. A visit retains only
//! the toggles and friendly team, never an address across respawns.
#![forbid(unsafe_code)]
use crate::{
    actors::{
        Actor, SESSION, SESSION_MODE, class,
        fields::HEALTH,
        pilots::{BLOCK, INDEX, OWNER, PROXY, RESPAWN},
    },
    damage::Recipient,
    menu::MODE,
    mission::assault::Account,
    mission::phase::{ASSAULT, PAUSE, PHASE, PLAY},
    observation::start::PROGRESS,
    profile::progress,
    records::Records,
    weapons::ammo::{self, Bank, Slot},
};

#[cfg(test)]
mod tests;

// IDs are part of recorded command streams. Append new actions.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
#[repr(u32)]
pub enum Command {
    Protect = 1,
    Heal,
    Ammo,
    Unlimited,
    Points,
    EnemyPoints,
    Friendly,
    Enemy,
    Clear,
    Boost,
}

impl Command {
    pub fn from_id(id: u32) -> Option<Self> {
        use Command::*;
        const ALL: [Command; 10] = [
            Protect,
            Heal,
            Ammo,
            Unlimited,
            Points,
            EnemyPoints,
            Friendly,
            Enemy,
            Clear,
            Boost,
        ];
        ALL.get(id.wrapping_sub(1) as usize).copied()
    }
    fn bit(self) -> u32 {
        1 << (self as u32)
    }
}

pub enum Change {
    Toggle,
    Reset(u32),
    Health {
        actor: Actor,
        previous: i16,
        block: u32,
        amount: i16,
    },
    Score {
        side: u32,
        before: u32,
        after: u32,
    },
    Boost([u32; 3]),
}

fn pointer(r: Records<'_>, key: u32, bytes: usize) -> bool {
    (0x1000_0000..0x8000_0000).contains(&key) && key & 3 == 0 && r.readable(key, bytes)
}

fn live(r: Records<'_>, key: u32) -> Option<Actor> {
    let actor = Actor::at(key)?;
    (pointer(r, key, 32) && actor.id(r) as i32 > 0 && actor.health(r) >= 0).then_some(actor)
}

struct Player {
    actor: Actor,
    block: u32,
    proxy: Actor,
}

impl Player {
    fn first(r: Records<'_>, paused: bool) -> Option<Self> {
        let phase = r.u32(PHASE);
        if !(phase == PLAY || paused && phase == PAUSE)
            || r.u8(MODE) > 1
            || !pointer(r, r.u32(SESSION), 4)
        {
            return None;
        }
        let actor = live(r, r.player_key(0))?;
        if actor.class(r) != class::PLAYER
            || actor.max_health(r) <= 0
            || !r.readable(actor.key(), (PROXY + 4) as usize)
        {
            return None;
        }
        let block = r.u32(actor.key() + BLOCK);
        if !pointer(r, block, (RESPAWN + 2) as usize)
            || r.u8(block + INDEX) != 0
            || r.u16(block + RESPAWN) as i16 > 0
        {
            return None;
        }
        let proxy = live(r, r.u32(actor.key() + PROXY))?;
        if proxy.class(r) != class::PLAYER_PROXY
            || !r.readable(proxy.key(), (OWNER + 4) as usize)
            || r.u32(proxy.key() + OWNER) != actor.key()
        {
            return None;
        }
        Some(Self {
            actor,
            block,
            proxy,
        })
    }

    fn counts(&self, r: Records<'_>) -> [u32; 3] {
        core::array::from_fn(|i| {
            Slot {
                player: self.block,
                index: i as u32,
            }
            .rounds(r, Bank::Boost)
            .max(0) as u32
        })
    }

    /// Check all definitions before granting the first round. A zero-capacity
    /// boost would swap descriptors without a last shot to restore them.
    fn grant(&self, r: Records<'_>, bank: Bank) -> bool {
        let slots = [0, 1, 2].map(|index| Slot {
            player: self.block,
            index,
        });
        if !slots.iter().all(|slot| slot.can_fill(r, bank)) {
            return false;
        }
        for slot in slots {
            match bank {
                Bank::Primary => {
                    ammo::refill(r, slot, -1);
                }
                Bank::Boost => ammo::boost(r, slot),
            }
        }
        true
    }
}

pub fn boost_counts(r: Records<'_>) -> Option<[u32; 3]> {
    Player::first(r, true).map(|p| p.counts(r))
}

fn assault(r: Records<'_>) -> Option<u32> {
    let session = r.u32(SESSION);
    (r.u8(MODE) == 0
        && (r.u8(PROGRESS + progress::PA as u32) as usize) < progress::ASSAULT.len()
        && pointer(r, session, 108)
        && r.u32(session + SESSION_MODE) == ASSAULT)
        .then_some(session)
}

pub struct Tools {
    pub flags: u32,
    team: u8,
}

impl Tools {
    pub const fn new() -> Self {
        Self { flags: 0, team: 0 }
    }
    pub fn on(&self, command: Command) -> bool {
        self.flags & command.bit() != 0
    }

    pub fn reset(&mut self) -> u32 {
        let previous = self.flags;
        *self = Self::new();
        previous
    }

    pub fn apply(&mut self, r: Records<'_>, command: Command) -> Option<Change> {
        use Command::*;
        if command == Clear {
            return Some(Change::Reset(self.reset()));
        }
        let p = Player::first(r, true)?;
        match command {
            Protect => self.flags ^= command.bit(),
            Unlimited => {
                if !self.on(command) && !p.grant(r, Bank::Primary) {
                    return None;
                }
                self.flags ^= command.bit();
            }
            Ammo => {
                if !p.grant(r, Bank::Primary) {
                    return None;
                }
            }
            Boost => {
                if !p.grant(r, Bank::Boost) {
                    return None;
                }
                return Some(Change::Boost(p.counts(r)));
            }
            Heal => {
                let previous = p.actor.health(r);
                let amount = p.actor.max_health(r);
                r.set_u16(p.actor.key() + HEALTH, amount as u16);
                r.set_u16(p.proxy.key() + HEALTH, amount as u16);
                return Some(Change::Health {
                    actor: p.actor,
                    previous,
                    block: p.block,
                    amount,
                });
            }
            Points | EnemyPoints | Friendly | Enemy => {
                let session = assault(r)?;
                let team = p.actor.team(r);
                if !matches!(team, 1 | 2) {
                    return None;
                }
                if matches!(command, Points | EnemyPoints) {
                    let side = u32::from(command == EnemyPoints);
                    let at = session + Account::Funds.offset(side);
                    let before = r.u32(at);
                    // Negative point totals also compare above the cap unsigned.
                    if before >= 9999 {
                        return None;
                    }
                    let after = (before + 100).min(9999);
                    r.set_u32(at, after);
                    return Some(Change::Score {
                        side,
                        before,
                        after,
                    });
                }
                self.team = team;
                self.flags ^= command.bit();
            }
            Clear => unreachable!(),
        }
        Some(Change::Toggle)
    }

    /// A temporarily absent pilot can recover. A present pilot missing a
    /// weapon definition must explicitly enable unlimited supply again.
    pub fn update(&mut self, r: Records<'_>) -> bool {
        if self.on(Command::Unlimited)
            && let Some(p) = Player::first(r, false)
            && !p.grant(r, Bank::Primary)
        {
            self.flags &= !Command::Unlimited.bit();
            return false;
        }
        true
    }

    pub fn protected(&self, r: Records<'_>, actor: Actor, target: Recipient) -> bool {
        use Command::*;
        if matches!(target, Recipient::Player) {
            return self.on(Protect) && Player::first(r, false).is_some_and(|p| p.actor == actor);
        }
        if !(self.on(Friendly) || self.on(Enemy))
            || r.u32(PHASE) != PLAY
            || assault(r).is_none()
            || !matches!(self.team, 1 | 2)
            || live(r, actor.key()).is_none()
            || actor.class(r) != class::ANIMATED
        {
            return false;
        }
        let team = actor.team(r);
        let tank = match team {
            1 => [75, 173, 87, 205, 144],
            2 => [77, 204, 154, 172, 185],
            _ => return false,
        };
        tank.contains(&(actor.number(r) & 0x7fff))
            && self.on(if team == self.team { Friendly } else { Enemy })
    }
}
