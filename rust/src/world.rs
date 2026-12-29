//! Synchronous operations still supplied by the host. A callback can end
//! the mission, replace a proxy or recycle the actor at the same address.
pub enum Part {
    Body,
    Proxy,
}

use crate::actors::Actor;
use crate::weapons_ffi::fc_request_effect;
use core::ffi::c_char;

unsafe extern "C" {
    fn fc_player_fatal(format: *const c_char, ...) -> !;
    #[cfg(feature = "module-tests")]
    fn fc_trigger_exit(actor: u32);
}

// SAFETY for value-only services: the pilot has validated the live actor
// and player block on the simulation thread. None of the calls borrow
// Rust-owned state, and each continuation checks the pilot again.
#[cfg(not(feature = "module-tests"))]
pub fn invalid_effect(kind: u8) -> ! {
    unsafe { fc_player_fatal(c"Invalid active effect type %u".as_ptr(), u32::from(kind)) }
}
pub fn fatal(actor: u32) -> ! {
    unsafe { fc_player_fatal(c"Invalid player transition for %u".as_ptr(), actor) }
}
pub fn sound(event: u32, actor: Actor) {
    crate::sound::event(event, actor.key())
}
#[cfg(not(feature = "module-tests"))]
pub fn exit(r: crate::records::Records<'_>, actor: Actor) {
    if crate::tactical::fade::trigger(r, actor.key()) {
        crate::sound::point(24, 0, 0);
    }
}
#[cfg(feature = "module-tests")]
pub fn exit(_: crate::records::Records<'_>, actor: Actor) {
    unsafe { fc_trigger_exit(actor.key()) }
}
pub fn effect(actor: Actor, code: u32) {
    unsafe {
        fc_request_effect(actor.key(), code, core::ptr::null(), 1, 0);
    }
}

pub fn transform(actor: Actor, proxy: Actor) {
    // Only the source model is overridden.
    let mut placement = [0u32; 19];
    placement[17] = proxy.shape().key();
    placement[18] = 0x4000;
    // SAFETY: the request reads the 19-word placement synchronously.
    unsafe {
        fc_request_effect(actor.key(), 4, placement.as_ptr().cast(), 1, 0);
    }
}
#[cfg(feature = "module-tests")]
mod probes {
    use super::*;
    use crate::{
        lifetime::Spawn,
        mission::{Result, State},
        movement::drive::Motion,
        player::{Player, turn::Controls},
        records::Records,
    };
    type Target = extern "C" fn(u32, bool, u32);
    static TARGET: State<Option<Target>> = State::new(None);
    #[unsafe(no_mangle)]
    extern "C" fn fc_test_target_turn(callback: Option<Target>) {
        TARGET.try_with(|v| *v = callback).unwrap();
    }
    pub fn observe_target(actor: Actor, elapsed: Option<u32>) -> bool {
        if let Some(callback) = TARGET.try_with(|v| *v).unwrap() {
            callback(actor.key(), elapsed.is_none(), elapsed.unwrap_or(0));
            true
        } else {
            false
        }
    }

    /// The order check owns its hooks for just this update. It needs no
    /// model data, animation clips, controller or loaded weapons.
    #[repr(C)]
    struct Order {
        drive: extern "C" fn(u32, u32, u32) -> Motion,
        land: extern "C" fn(u32, u32, u16),
        acquire: extern "C" fn(u32, u8),
        center: extern "C" fn(u32),
        mounts: extern "C" fn(u32, u32),
        retain: extern "C" fn(u32, u32),
        fire: extern "C" fn(u32),
        camera: extern "C" fn(u32, u32, u32),
        relocate: extern "C" fn(u32, Spawn),
    }
    impl Controls for Order {
        fn requests(&self, _: Records<'_>, _: Actor) {
            panic!("unexpected command in the order example")
        }
        fn relocate(&self, player: Player, spawn: Spawn) -> Result<()> {
            (self.relocate)(player.checked_actor()?, spawn);
            Ok(())
        }
        // Keep the overshoot and clocks visible to the order assertions.
        fn reset_motion(&self, _: Player) -> Result<()> {
            Ok(())
        }
        fn on_return(&self, _: Player) -> Result<()> {
            Ok(())
        }
        fn drive(&self, _: Records<'_>, actor: Actor, elapsed: u32, steps: u32) -> Motion {
            (self.drive)(actor.key(), elapsed, steps)
        }
        fn landing(&self, r: Records<'_>, actor: Actor, amount: u16) {
            (self.land)(actor.key(), actor.number(r).into(), amount)
        }
        fn fall(&self, _: Records<'_>, _: Actor) {
            panic!("unexpected fall in the order example")
        }
        fn acquire(&self, _: Records<'_>, actor: Actor) {
            (self.acquire)(actor.key(), 1)
        }
        fn center(&self, _: Records<'_>, actor: Actor) {
            (self.center)(actor.shape().key())
        }
        fn mounts(&self, _: Records<'_>, proxy: Actor, elapsed: u32) {
            (self.mounts)(proxy.key(), elapsed)
        }
        fn retain(&self, _: Records<'_>, actor: Actor, elapsed: u32) {
            (self.retain)(actor.key(), elapsed)
        }
        fn fire(&self, _: Records<'_>, actor: Actor) {
            (self.fire)(actor.key())
        }
        fn camera(&self, _: Records<'_>, actor: Actor, elapsed: u32, steps: u32) {
            (self.camera)(actor.key(), elapsed, steps)
        }
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_test_tick_player(actor: u32, elapsed: u32, order: Order) {
        crate::bindings::live(actor, |p| p.tick(elapsed, &order));
    }
}
#[cfg(feature = "module-tests")]
pub use probes::observe_target;
