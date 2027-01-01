//! One live pilot update, in simulation order. The player waiting to
//! respawn spends the last turn of that wait getting back on the map.
//! Only the following turn can consume movement or fire a shot.
use super::{Actor, CLOCK, PHASE, Player, Result, SESSION};
use crate::actors::fields::{INBOX, POSITION};
use crate::actors::pilots::MUZZLE;
use crate::actors::pilots::{ACTIONS, FORM, MOVE_REMAINDER, POSE_REMAINDER, TARGET};
use crate::clock::substeps;
use crate::movement::drive::Motion;
use crate::records::Records;
use crate::{actors_ffi, contacts, movement_ffi, targeting, terrain_ffi, weapons_ffi, world};

use crate::mission::{
    assault::{Account, Scorecard},
    phase::PLAY,
};
const LOSS_MARKER: u32 = 222;

/// A callback can replace the pilot, even at the same address. Recheck
/// the generation before touching the body or resolving its proxy again.
pub trait Controls {
    fn requests(&self, r: Records<'_>, actor: Actor) {
        super::setup::requests(r, actor);
    }
    fn relocate(&self, player: Player, spawn: crate::lifetime::Spawn) -> Result<()> {
        player.relocate(spawn)
    }
    fn reset_motion(&self, player: Player) -> Result<()> {
        player.reset_motion()
    }
    fn on_return(&self, player: Player) -> Result<()> {
        player.on_return()
    }
    fn drive(&self, r: Records<'_>, actor: Actor, elapsed: u32, steps: u32) -> Motion;
    fn landing(&self, r: Records<'_>, actor: Actor, amount: u16);
    fn fall(&self, r: Records<'_>, actor: Actor);
    fn acquire(&self, r: Records<'_>, actor: Actor);
    fn center(&self, r: Records<'_>, actor: Actor);
    fn mounts(&self, r: Records<'_>, proxy: Actor, elapsed: u32);
    fn retain(&self, r: Records<'_>, actor: Actor, elapsed: u32);
    fn fire(&self, r: Records<'_>, actor: Actor);
    fn camera(&self, r: Records<'_>, actor: Actor, elapsed: u32, steps: u32);
}

pub struct Live;

impl Controls for Live {
    fn drive(&self, r: Records<'_>, actor: Actor, elapsed: u32, steps: u32) -> Motion {
        movement_ffi::drive(r, actor, elapsed, steps)
    }
    fn landing(&self, r: Records<'_>, actor: Actor, amount: u16) {
        actors_ffi::damage::landing(r, actor, amount);
    }
    fn fall(&self, r: Records<'_>, actor: Actor) {
        let position = contacts::vector(r, actor.key() + POSITION);
        let height =
            terrain_ffi::query(r, position, false, false, true).map_or(0, |sample| sample.height);
        if height > position[1].wrapping_add(0x3800) {
            actors_ffi::damage::hit(r, actor, i32::from(actor.health(r)) + 1, 0);
        }
    }
    fn acquire(&self, r: Records<'_>, actor: Actor) {
        #[cfg(feature = "module-tests")]
        if world::observe_target(actor, None) {
            return;
        }
        targeting::acquire(r, actor, true);
    }
    fn center(&self, r: Records<'_>, actor: Actor) {
        actor.shape().refresh_center(r);
    }
    fn mounts(&self, r: Records<'_>, proxy: Actor, elapsed: u32) {
        crate::mounts::update(r, proxy, elapsed);
    }
    fn retain(&self, r: Records<'_>, actor: Actor, elapsed: u32) {
        #[cfg(feature = "module-tests")]
        if world::observe_target(actor, Some(elapsed)) {
            return;
        }
        targeting::tick(r, actor, elapsed);
    }
    fn fire(&self, r: Records<'_>, actor: Actor) {
        weapons_ffi::fire(r, actor)
    }
    fn camera(&self, r: Records<'_>, actor: Actor, elapsed: u32, steps: u32) {
        crate::camera_ffi::update(r, actor, elapsed, steps);
    }
}

impl Player<'_> {
    pub fn down(self) -> Result<()> {
        // Clear it even when the actor's end script refuses to finish.
        let field = self.pilot.block() + LOSS_MARKER;
        let effects = self.records.u8(field) == 0;
        self.records.set_u8(field, 0);
        self.lose(effects)
    }

    fn record_time(self, slot: i8, elapsed: u32) {
        let r = self.records;
        let player = self.pilot.block();
        let form = r.u8(player + FORM) as i8;
        let field = Scorecard::form_clock(player, form);
        r.set_u32(field, r.u32(field).wrapping_add(elapsed));
        let first = Scorecard::pilot(player).first_outpost();
        if r.u32(first) == 0 && r.u32(Account::Outposts.at(r.u32(SESSION), slot)) as i32 > 0 {
            r.set_u32(first, r.u32(CLOCK));
        }
    }

    fn move_from_input(
        self,
        controls: &impl Controls,
        slot: u32,
        elapsed: u32,
        steps: u32,
    ) -> Result<()> {
        let r = self.records;
        let published = r.u32(crate::input::keyboard::BUTTONS.wrapping_add(slot << 2));
        r.set_u32(
            self.pilot.block() + ACTIONS,
            crate::input::Actions::from_published(published).0,
        );
        let motion = controls.drive(r, self.body, elapsed, steps);
        self.checked_actor()?;
        if motion.started_change {
            world::transform(self.body, self.proxy()?);
            self.checked_actor()?;
            world::sound(21, self.body);
            self.checked_actor()?;
        }
        if motion.landing_damage != 0 {
            controls.landing(r, self.body, motion.landing_damage as u16);
            self.checked_actor()?;
        }
        Ok(())
    }

    pub fn tick(self, elapsed: u32, controls: &impl Controls) -> Result<()> {
        let r = self.records;
        let actor = self.body;
        let player = self.pilot.block();
        r.set_u8(player + MUZZLE, 0xff);
        self.show_health()?;
        if r.u8(actor.key() + INBOX) != 0 {
            controls.requests(r, actor);
            self.checked_actor()?;
        }
        if r.u8(player + LOSS_MARKER) != 0 {
            controls.fall(r, actor);
            self.checked_actor()?;
        }
        if !self.can_control(elapsed, controls)? {
            return Ok(());
        }
        let movement_steps = substeps(r, actor.key() + MOVE_REMAINDER, elapsed, 3);
        let pose_steps = substeps(r, actor.key() + POSE_REMAINDER, elapsed, 1);
        let slot = actor.player_slot(r) as i8;
        if self.in_assault()? {
            self.record_time(slot, elapsed);
        }
        if slot < 2 {
            if r.u32(PHASE) == PLAY {
                self.move_from_input(controls, slot as u32, elapsed, movement_steps)?;
            }
            // The loss of a target later in this pass cannot cause immediate
            // reacquisition. Manual cycling during fire comes after retention.
            if r.u32(player + TARGET) == 0 {
                controls.acquire(r, actor);
                self.checked_actor()?;
            }
        }
        controls.center(r, actor);
        self.checked_actor()?;
        controls.mounts(r, self.proxy()?, elapsed);
        self.checked_actor()?;
        controls.retain(r, actor, elapsed);
        self.checked_actor()?;
        // A targeting callback can end play after movement. Skip the shot
        // in that case, but still run the camera before aging protection.
        if r.u32(PHASE) == PLAY {
            controls.fire(r, actor);
            self.checked_actor()?;
        }
        controls.camera(r, actor, elapsed, pose_steps);
        self.checked_actor()?;
        self.finish_turn(elapsed);
        Ok(())
    }
}
