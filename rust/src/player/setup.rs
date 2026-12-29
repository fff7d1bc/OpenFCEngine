//! Build the controllable body and its independently scheduled proxy.
//! The proxy inherits unadjusted health. The final ranked floor sample
//! sets the return point, distinct from the opening view's floor.
use super::{
    Actor, HEALTH, INDEX, LIMIT, MODE, PLAYER_COUNT, PROFILE, PROXY, Player, Records, Result,
    SESSION,
};
use crate::actors::fields;
use crate::actors::fields::{DAMAGE_KIND, KILLER, POSITION, RETIRE_SCRIPT as RETURN_SCRIPT};
use crate::actors::messages;
use crate::actors::pilots::{
    ACTIONS, BLEND, CHANGING, FORM, GRANT, HEADING, JUMP_FLAGS, MOVE_REMAINDER, SHAKE, SUPPORT,
    TARGET,
};
use crate::actors_ffi::player as host;
use crate::camera;
use crate::contacts::{store_vector, vector};
use crate::lifetime::Spawn;
use crate::{bindings, camera_ffi, movement_ffi, recovery, terrain_ffi};

pub const BLOCK_BYTES: u32 = 808;
const ATTACHMENTS: u32 = 224;
const AIM: u32 = 190;

const METER: u32 = 84;
const EQUIPPED: u32 = 144;
const LATCH: u32 = 165;
const HEAVY_TIMER: u32 = 372;
const LEFT_MOUNT: u32 = 376;
const MODEL_BYTES: u32 = 76;
const REQUESTED: u32 = 765;
const TRACKING: u32 = 768;
const MAP_OPEN: u32 = 784;
const OVERRIDE: u32 = 785;

#[derive(Clone, Copy)]
pub struct Definition(pub u32);
pub struct References(pub u32);

pub fn assign(r: Records<'_>, body: Actor, block: u32) {
    r.set_u32(body.key() + PROFILE, block);
    // Only the statistics prefix is cleared here. The remaining fields
    // are initialized in the order in which the body acquires services.
    for offset in (0..48).step_by(4) {
        r.set_u32(block + offset, 0);
    }
}

pub fn create(
    r: Records<'_>,
    body: Actor,
    block: u32,
    preferred: i8,
    definition: Definition,
    links: References,
) -> Result<()> {
    let flags = body.key() + fields::DRAW_FLAGS;
    r.set_u8(flags, (r.u8(flags) & 0xef) | 32);
    r.set_u32(PLAYER_COUNT, r.u32(PLAYER_COUNT).wrapping_add(1));
    let player = bindings::publish(r, body, block, preferred)?;
    let slot = player.pilot.slot().index();
    r.set_u8(block + INDEX, slot);
    r.set_u8(block + JUMP_FLAGS, 0);
    spawn(r, body, definition);
    player.checked_actor()?;
    player.attach_models(links)?;
    player.proxy()?;
    let spawn = player.place(definition)?;
    player.initial_health()?;
    player.reset_motion()?;
    player.pilot.created(spawn)
}

pub fn pose(r: Records<'_>, actor: Actor, player: u32, heading: i16) {
    let (direction, alternate) = recovery::pose(heading);
    r.set_u16(actor.key() + HEADING, direction);
    r.set_u8(player + REQUESTED, alternate.into());
    r.set_u8(player + FORM, alternate.into());
}

fn bind(r: Records<'_>, key: u32, mask: u32) {
    r.set_u32(key, mask);
    r.set_u32(key + 4, 2); // released
}

pub fn spawn(r: Records<'_>, body: Actor, definition: Definition) {
    use crate::mission::phase::LOADOUT;
    const CAMERA: u32 = 0x40000;
    const MAP: u32 = 0x80000;
    const TARGET_CHANGE: u32 = 0x800000;
    const SPECIAL: u32 = 0x1000000;
    const USE: u32 = 0x2000000;
    #[cfg(feature = "module-tests")]
    crate::module_tests::player::camera(0, body, 0);
    camera::prepare(r);
    let player = r.u32(body.key() + PROFILE);
    pose(r, body, player, r.u16(definition.0 + 36) as i16);
    r.set_u16(body.key() + HEADING + 2, 0);
    r.set_u16(body.key() + HEADING + 4, 0);

    let index = r.u8(player + INDEX);
    if index < 2 {
        let kit = r.u32(SESSION) + LOADOUT + 12 * u32::from(index);
        for slot in 0..3 {
            r.set_u8(player + EQUIPPED + slot, r.u8(kit + 4 * slot));
        }
    }
    r.set_u16(player + GRANT, 0);
    r.set_u8(player + CHANGING, 0);
    r.set_u32(player + BLEND, 0);
    bind(r, player + 68, CAMERA);
    let mut view = camera_ffi::Host(r);
    let mode = camera::opening(r, &mut view, player, index);
    r.set_u16(player + super::IMPACT_TIME, 0);
    r.set_u32(player + TARGET, 0);

    let position = vector(r, definition.0 + 8);
    store_vector(r, body.key() + POSITION, position);
    let height =
        terrain_ffi::query(r, position, false, false, false).map_or(0, |floor| floor.height);
    r.set_u32(body.key() + POSITION + 4, height as u32);
    bind(r, player + 52, TARGET_CHANGE);
    bind(r, player + 76, SPECIAL);
    r.set_u8(player + LATCH, 3);
    r.set_u32(player + ACTIONS, 0);
    bind(r, player + 796, MAP);
    r.set_u8(player + MAP_OPEN, 0);
    bind(r, player + 60, USE);
    crate::actors_ffi::vitals::reset(r, player + METER);
    r.set_u16(body.key() + AIM, 0);
    r.set_u16(body.key() + AIM + 2, 0);
    #[cfg(feature = "module-tests")]
    crate::module_tests::player::camera(1, body, mode);
    camera::start(r, &mut view, body, u32::from(mode));
    #[cfg(feature = "module-tests")]
    crate::module_tests::player::camera(2, body, mode);
}

/// Revisit a consumed slot after shifting the remaining inbox. An
/// ignored camera request is still consumed. Other commands stay put.
pub fn requests(r: Records<'_>, body: Actor) {
    let player = r.u32(body.key() + PROFILE);
    messages::consume(r, body, |message| {
        let value = message.value(r);
        match message.command {
            95 => r.set_u32(player + TARGET, 0),
            96 => {
                let key = r.u32(body.key() + PROFILE) + SHAKE;
                r.set_u16(key, r.u16(key).wrapping_add(u16::from(value) << 7));
            }
            97 => camera::request(r, &mut camera_ffi::Host(r), player, value),
            98 => {
                if r.u8(player + CHANGING) == 0 {
                    r.set_u8(player + REQUESTED, value);
                }
            }
            _ => return false,
        }
        true
    });
}

impl Player<'_> {
    fn attach_models(self, links: References) -> Result<()> {
        let r = self.records;
        let actor = self.body.key();
        let player = self.pilot.block();
        r.set_u32(actor + SUPPORT, 0);
        for i in 0..4 {
            let slot = r.u32(links.0 + 24 + 8 * i);
            r.set_u32(
                actor + ATTACHMENTS + 4 * i,
                if slot == 0 { 0 } else { r.u32(slot) },
            );
        }
        r.set_u16(player + HEAVY_TIMER + 2, 0);
        r.set_u16(player + HEAVY_TIMER, 0);
        // Each heavy gun animates independently even when both share
        // the same model data. The main gun follows the two instances.
        for (i, link) in [4, 4, 8].into_iter().enumerate() {
            crate::contacts::Shape::at(player + LEFT_MOUNT + MODEL_BYTES * i as u32).initialize(
                r,
                r.u32(actor + ATTACHMENTS + link),
                0,
            );
            self.checked_actor()?;
        }
        self.body
            .set_flags(r, (self.body.flags(r) & 0xfeff_ffae) | 0x4080_0300);
        let companion = host::proxy(r, self.body);
        self.checked_actor()?;
        r.set_u32(actor + PROXY, companion);
        let proxy = self.proxy()?;
        proxy.set_flags(r, proxy.flags(r) | 16);
        self.body.set_flags(r, self.body.flags(r) | 8);
        proxy.set_flags(r, proxy.flags(r) | 8);
        r.set_u8(actor + MOVE_REMAINDER, 0);
        r.set_u32(actor + KILLER, 0);
        Ok(())
    }

    fn place(self, definition: Definition) -> Result<Spawn> {
        let r = self.records;
        let player = self.pilot.block();
        let rank = crate::terrain::layer_rank(r.u8(definition.0 + 38) as i8);
        let position = self.body.key() + POSITION;
        let height = terrain_ffi::ranked(r, vector(r, position), rank);
        self.checked_actor()?;
        r.set_u32(position + 4, height.wrapping_add(512) as u32);
        let spawn = Spawn {
            position: vector(r, position),
            heading: r.u16(definition.0 + 36) as i16,
        };
        r.set_u32(player + TRACKING, 0);
        r.set_u16(player + 766, 0);
        r.set_u8(player + 787, 0);
        r.set_u8(player + OVERRIDE, 0);
        Ok(spawn)
    }

    fn initial_health(self) -> Result<()> {
        use crate::mission::codes::OVERRIDE as PROTECTION;
        let r = self.records;
        let side = self.body.player_slot(r);
        let session = r.u32(SESSION);
        let coop = r.u32(session + 12) == 2 && r.u32(session + MODE) == 0;
        let option = r.u32(session + if side == 0 { 8 } else { 152 });
        let base = r.u16(self.body.key() + LIMIT) as i16;
        let (limit, protected) = recovery::initial_health(base, coop, option);
        if protected {
            r.set_u8(PROTECTION.wrapping_add_signed(i32::from(side as i8)), 1);
        }
        r.set_u16(self.body.key() + HEALTH, limit as u16);
        r.set_u16(self.body.key() + LIMIT, limit as u16);
        crate::actors_ffi::vitals::initialize(
            self.records,
            self.pilot.block() + METER,
            limit.into(),
            limit.into(),
        );
        self.checked_actor()?;
        Ok(())
    }

    pub(super) fn reset_motion(self) -> Result<()> {
        movement_ffi::reset(self.records, self.body);
        self.checked_actor()?;
        Ok(())
    }

    pub(super) fn relocate(self, spawn: Spawn) -> Result<()> {
        let r = self.records;
        let actor = self.body.key();
        let proxy = self.proxy()?;
        let player = self.pilot.block();
        r.set_u8(actor + DAMAGE_KIND, r.u8(actor + DAMAGE_KIND) & 15);
        store_vector(r, actor + POSITION, spawn.position);
        self.body.shape().refresh_center(r);
        let mounting_point = self.body.shape().socket(r, 0);
        self.checked_actor()?;
        store_vector(r, proxy.key() + POSITION, mounting_point);
        pose(r, self.body, player, spawn.heading);
        let proxy = self.proxy()?;
        r.set_u16(actor + HEADING + 4, 0);
        r.set_u16(actor + HEADING + 2, 0);
        r.set_u32(actor + SUPPORT, 0);
        self.body.set_flags(r, self.body.flags(r) & 0xfcff_ffef);
        proxy.set_flags(r, proxy.flags(r) & 0xfcff_ffff);
        r.set_u8(player + CHANGING, 0);
        r.set_u16(actor + HEALTH, r.u16(actor + LIMIT));
        self.show_health()
    }

    pub(super) fn on_return(self) -> Result<()> {
        let program = self.records.u32(self.body.key() + RETURN_SCRIPT);
        if program != 0 {
            host::on_return(self.records, self.body, program);
            self.checked_actor()?;
        }
        Ok(())
    }
}
