//! C entry points. Only the game thread enters the record view. Success is
//! positive, zero means a stale continuation stopped, -1 is a bad transition.
use crate::lifetime::{Error, Pilot, Roster, Spawn, Turn};
use crate::mission::{Result, Store};
use crate::player::Player;
use crate::records::enter;

// Only this module can mutate the live roster. Code handling transitions
// can change the state of its own pilot, but cannot publish numeric keys,
// replace the roster or reset the generation counter.
static LIVE: Store = Store::new();

pub fn published() -> crate::mission::Published<'static> {
    LIVE.published()
}

impl Pilot {
    pub fn check(self) -> Result<()> {
        LIVE.check(self)
    }

    pub fn created(self, spawn: Spawn) -> Result<()> {
        LIVE.access(|r| r.created(self, spawn))
    }

    pub fn wait(self, effects: bool) -> Result<u16> {
        LIVE.access(|r| r.wait(self, effects))
    }

    pub fn depart(self) -> Result<()> {
        LIVE.access(|r| r.depart(self))
    }

    pub fn advance(self, elapsed: u32) -> Result<Turn> {
        LIVE.access(|r| r.advance(self, elapsed))
    }

    pub fn restored(self) -> Result<()> {
        LIVE.access(|r| r.restored(self))
    }
}

// A stale publication must fail before reading even one byte. A shutdown
// or a callback can have removed every page since the handle was captured.
fn with_player<T>(pilot: Result<Pilot>, action: impl FnOnce(Player<'_>) -> Result<T>) -> Result<T> {
    let pilot = pilot?;
    // SAFETY: all callers are the synchronous simulation entry points below.
    // The host keeps the page directory valid even when it replaces a region.
    unsafe { enter(|r| action(Player::new(pilot, r)?)) }
}

#[cfg(feature = "module-tests")]
fn owner(actor: u32, block: u32, generation: u64) -> Result<Pilot> {
    LIVE.access(|r| r.owner(actor, block, generation))
}

fn status(result: Result<()>) -> i32 {
    match result {
        Ok(()) => 1,
        Err(Error::Stale) => 0,
        Err(_) => -1,
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_rs_players_begin() -> i32 {
    status(begin())
}
pub(crate) fn begin() -> Result<()> {
    LIVE.access(Roster::begin)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_rs_players_end() -> i32 {
    status(end())
}
pub(crate) fn end() -> Result<()> {
    LIVE.access(Roster::end)
        .map(|()| crate::actors::SCHEDULER.discard())
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_rs_players_shutdown() {
    crate::actors::SCHEDULER.discard();
    let _ = LIVE.access(|roster| {
        roster.shutdown();
        Ok(())
    });
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_rs_player_handle(actor: u32) -> u64 {
    LIVE.access(|roster| Ok(roster.lookup(actor).map_or(0, |p| p.generation())))
        .unwrap_or(0)
}

/// Publish after the actor factory has allocated both records and before
/// the first setup service can refer to this player's slot.
pub fn publish(
    r: crate::records::Records<'_>,
    body: crate::actors::Actor,
    block: u32,
    preferred: i8,
) -> Result<Player<'_>> {
    let pilot = LIVE.access(|roster| roster.publish(body.key(), block, preferred))?;
    Player::new(pilot, r)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_rs_player_release(actor: u32, block: u32, generation: u64) -> i32 {
    status(LIVE.access(|r| {
        let pilot = r.owner(actor, block, generation)?;
        r.release(pilot)
    }))
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_rs_player_loss(actor: u32, block: u32, generation: u64, effects: u8) -> i32 {
    status(with_player(owner(actor, block, generation), |p| {
        p.lose(effects != 0)
    }))
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_rs_player_turn(actor: u32, block: u32, generation: u64, elapsed: u32) -> i32 {
    match with_player(owner(actor, block, generation), |p| {
        p.can_control(elapsed, &crate::player::turn::Live)
    }) {
        Ok(true) => 1,
        Ok(false) | Err(Error::Stale) => 0,
        Err(_) => -1,
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_rs_player_finish_turn(
    actor: u32,
    block: u32,
    generation: u64,
    elapsed: u32,
) -> i32 {
    status(with_player(owner(actor, block, generation), |p| {
        p.finish_turn(elapsed);
        Ok(())
    }))
}

/// Resolve the occupant once. A callback that recycles either key ends
/// this turn. No roster lock or borrow is held during the callback.
pub fn live(actor: u32, action: impl FnOnce(Player<'_>) -> Result<()>) {
    let result = LIVE
        .access(|roster| Ok(roster.lookup(actor)))
        .and_then(|pilot| {
            if let Some(pilot) = pilot {
                with_player(Ok(pilot), action)
            } else {
                Ok(())
            }
        });
    if status(result) < 0 {
        crate::world::fatal(actor);
    }
}

pub fn tick(actor: u32, elapsed: u32) {
    live(actor, |player| {
        player.tick(elapsed, &crate::player::turn::Live)
    });
}

pub fn down(actor: u32) {
    live(actor, |player| player.down());
}

pub fn release(actor: u32, block: u32) {
    let result = LIVE.access(|r| {
        let pilot = r
            .lookup(actor)
            .filter(|p| p.block() == block)
            .ok_or(Error::Stale)?;
        r.release(pilot)
    });
    if result.is_err() {
        crate::world::fatal(actor);
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_player_death(actor: u32) {
    down(actor);
}
