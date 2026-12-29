//! A checked pilot's view of the shared actor, proxy and player block.
//! Only values cross callbacks. The next operation resolves the live pair.
#![forbid(unsafe_code)]
use crate::actors::fields::{HEALTH, ID, MAX_HEALTH as LIMIT};
use crate::actors::pilots::{BLOCK as PROFILE, OWNER, PROXY};
use crate::actors::{
    Actor, CLOCK, PLAYER_COUNT, SESSION, SESSION_MODE as MODE,
    pilots::{BLINK, INDEX, RESPAWN},
};
use crate::flight::STATE as CAPTAIN_STATE;
use crate::lifetime::{Error, Pilot, Turn};
use crate::mission::Result;
use crate::mission::phase::ASSAULT;
use crate::records::Records;
use crate::recovery;
use crate::world::{self, Part};

pub mod setup;
pub mod turn;

use crate::actors::CAPTAIN;
use crate::mission::phase::{LEAVE, PHASE};

const HIDDEN: u32 = 0x00800000;
const CAPTAIN_COUNTDOWN: u32 = 24;
const CAPTAIN_KILLS: u32 = 60;

const KILLS: u32 = 20;
const LOSSES: u32 = 22;
const FIRST_LOSS: u32 = 32;
const BOOSTS: u32 = 138;
const IMPACT_TIME: u32 = 794;
const PROTECTION: u32 = 806;
const PLAYER_BYTES: usize = setup::BLOCK_BYTES as usize;

#[derive(Clone, Copy)]
pub struct Player<'call> {
    pilot: Pilot,
    body: Actor,
    records: Records<'call>,
}

impl<'call> Player<'call> {
    pub fn new(pilot: Pilot, records: Records<'call>) -> Result<Self> {
        let body = Actor::at(pilot.actor()).ok_or(Error::InvalidKey)?;
        let view = Self {
            pilot,
            body,
            records,
        };
        view.check_block()?;
        Ok(view)
    }

    fn key(self, key: u32, bytes: usize) -> Result<u32> {
        if key == 0 || !self.records.readable(key, bytes) {
            return Err(Error::InvalidKey);
        }
        Ok(key)
    }

    // The generation check must come first after a callback. The arena
    // may already have been replaced, even at exactly the same keys.
    pub fn checked_actor(self) -> Result<u32> {
        self.pilot.check()?;
        self.check_block()?;
        Ok(self.body.key())
    }

    fn check_block(self) -> Result<()> {
        let actor = self.key(self.body.key(), 244)?;
        if self.records.u32(actor + PROFILE) != self.pilot.block() {
            return Err(Error::Stale);
        }
        self.key(self.pilot.block(), PLAYER_BYTES)?;
        Ok(())
    }

    fn proxy(self) -> Result<Actor> {
        let r = self.records;
        let key = self.key(r.u32(self.body.key() + PROXY), 184)?;
        Actor::at(key)
            .filter(|actor| actor.class(r) == 18 && r.u32(key + OWNER) == self.body.key())
            .ok_or(Error::Stale)
    }

    #[cfg(feature = "module-tests")]
    pub fn accept_fixture(self, spawn: crate::lifetime::Spawn) -> Result<()> {
        self.proxy()?;
        self.pilot.created(spawn)
    }

    fn in_assault(self) -> Result<bool> {
        let session = self.key(self.records.u32(SESSION), 96)?;
        Ok(self.records.u32(session + MODE) == ASSAULT)
    }

    fn hide_pair(self, hidden: bool) -> Result<()> {
        let r = self.records;
        for actor in [self.body, self.proxy()?] {
            let id = actor.id(r);
            r.set_u32(
                actor.key() + ID,
                if hidden { id | HIDDEN } else { id & !HIDDEN },
            );
        }
        Ok(())
    }

    fn protect_pair(self, waiting: bool) -> Result<()> {
        let r = self.records;
        let proxy = self.proxy()?;
        for actor in [self.body, proxy] {
            actor.set_flags(r, recovery::wait_flags(actor.flags(r), waiting));
        }
        if waiting {
            let health = r.u16(self.body.key() + LIMIT);
            r.set_u16(proxy.key() + HEALTH, health);
            r.set_u16(self.body.key() + HEALTH, health);
        }
        Ok(())
    }

    fn increment(self, field: u32) {
        self.records
            .set_u16(field, self.records.u16(field).wrapping_add(1));
    }

    fn count_loss(self) -> Result<()> {
        let r = self.records;
        let profile = self.pilot.block();
        if r.u32(profile + FIRST_LOSS) == 0 {
            r.set_u32(profile + FIRST_LOSS, r.u32(CLOCK));
        }
        self.increment(profile + LOSSES);

        // A tagged indirect hit can belong to the opposing pilot or captain.
        let Some(killer) = self.body.killer(r) else {
            return Ok(());
        };
        self.key(killer.key(), 22)?;
        let solo = r.u32(PLAYER_COUNT) == 1;
        let opponent = if solo {
            r.u32(CAPTAIN)
        } else {
            let slot = r.u8(profile + INDEX);
            if slot > 1 {
                return Err(Error::InvalidSlot);
            }
            r.player_key(u32::from(slot ^ 1))
        };
        let Some(other) = Actor::at(opponent) else {
            return Ok(());
        };
        self.key(opponent, if solo { 312 } else { 176 })?;
        let (first, second) = recovery::credit(killer.number(r), other.number(r), solo);
        if first == second {
            if solo {
                let brain = self.key(r.u32(opponent + CAPTAIN_STATE), 62)?;
                self.increment(brain + CAPTAIN_KILLS);
                r.set_u16(brain + CAPTAIN_COUNTDOWN, 0);
            } else {
                let player = self.key(r.u32(opponent + PROFILE), PLAYER_BYTES)?;
                self.increment(player + KILLS);
            }
        }
        Ok(())
    }

    fn show_health(self) -> Result<()> {
        crate::actors_ffi::vitals::meter(
            self.records,
            self.pilot.block(),
            self.body.health(self.records),
        );
        self.checked_actor()?;
        Ok(())
    }

    fn debris(self) -> Result<()> {
        const DEBRIS_MODEL: u32 = 236;
        let model = self.records.u32(self.body.key() + DEBRIS_MODEL);
        let point = self.proxy()?.shape().center(self.records);
        crate::weapons_ffi::debris(self.records, model, point, self.body);
        self.checked_actor()?;
        Ok(())
    }

    fn effect(self, part: Part) -> Result<()> {
        match part {
            Part::Body => world::effect(self.body, 3),
            Part::Proxy => world::effect(self.proxy()?, 9),
        }
        self.checked_actor()?;
        Ok(())
    }

    fn refresh(self, part: Part) -> Result<()> {
        use crate::actors::fields::BANDS;
        const SKIP_BANDS: u32 = 0x40000;
        let actor = match part {
            Part::Body => self.body,
            Part::Proxy => self.proxy()?,
        };
        if self.records.u8(actor.key() + BANDS) != 0 && actor.flags(self.records) & SKIP_BANDS == 0
        {
            crate::actors_ffi::vitals::injury(self.records, actor, 0);
            self.checked_actor()?;
        }
        Ok(())
    }

    fn lost_handlers(self) -> Result<()> {
        use crate::actors::fields::HANDLER;
        use crate::actors::handler::{LOST_PLAYER, LOST_PROXY};
        self.show_health()?;
        let proxy = self.proxy()?;
        self.records.set_u32(self.body.key() + HANDLER, LOST_PLAYER);
        self.records.set_u32(proxy.key() + HANDLER, LOST_PROXY);
        Ok(())
    }

    pub fn lose(self, effects: bool) -> Result<()> {
        let ended = crate::actors_ffi::death::player(self.records, self.body, effects);
        self.checked_actor()?;
        if !ended {
            return Ok(());
        }
        if effects {
            self.debris()?;
            self.effect(Part::Body)?;
            self.effect(Part::Proxy)?;
            if self.in_assault()? {
                world::sound(65, self.body);
                self.checked_actor()?;
            }
        }
        self.hide_pair(true)?;
        if self.in_assault()? {
            let delay = self.pilot.wait(effects)?;
            self.records.set_u16(self.pilot.block() + RESPAWN, delay);
            self.protect_pair(true)?;
            self.refresh(Part::Body)?;
            // The body callback can replace the proxy or the entire mission.
            self.refresh(Part::Proxy)?;
            self.count_loss()
        } else {
            if self.records.u32(PHASE) != LEAVE {
                world::exit(self.records, self.body);
                self.checked_actor()?;
            }
            self.proxy()?;
            self.lost_handlers()?;
            self.pilot.depart()
        }
    }

    fn countdown(self, offset: u32, elapsed: u32) {
        let field = self.pilot.block() + offset;
        let step = recovery::countdown(self.records.u16(field), elapsed);
        if step.spent {
            self.records.set_u16(field, step.remaining);
        }
    }

    pub fn can_control(self, elapsed: u32, controls: &impl turn::Controls) -> Result<bool> {
        self.countdown(IMPACT_TIME, elapsed);
        let clock = self.pilot.block() + RESPAWN;
        match self.pilot.advance(elapsed)? {
            Turn::Control => {
                self.records.set_u16(clock, 0);
                return Ok(true);
            }
            Turn::Wait(remaining) => self.records.set_u16(clock, remaining),
            Turn::Inactive => (),
            Turn::Restore { remaining, spawn } => {
                self.records.set_u16(clock, remaining);
                self.protect_pair(false)?;
                self.hide_pair(false)?;
                controls.relocate(self, spawn)?;
                self.checked_actor()?;
                for slot in 0..3 {
                    #[cfg(feature = "module-tests")]
                    crate::weapons_ffi::refills::observe(self.checked_actor()?, slot);
                    self.checked_actor()?;
                    let supply = crate::weapons::ammo::Slot::of(self.records, self.body, slot);
                    crate::weapons::ammo::refill(self.records, supply, -1);
                }
                self.checked_actor()?;
                for slot in 0..3 {
                    self.records
                        .set_u16(self.pilot.block() + BOOSTS + 2 * slot, 0);
                }
                controls.reset_motion(self)?;
                // A return script may immediately cause another loss.
                self.pilot.restored()?;
                controls.on_return(self)?;
            }
        }
        // Even the update that restored the pilot was spent waiting.
        Ok(false)
    }

    // Only the active path reaches the camera. Its writes must be visible.
    pub fn finish_turn(self, elapsed: u32) {
        self.countdown(BLINK, elapsed);
        self.countdown(PROTECTION, elapsed);
    }
}
