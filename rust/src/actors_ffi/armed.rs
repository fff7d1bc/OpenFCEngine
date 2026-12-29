//! A class 26 or 27 weapon uses its own actor as the firing parent.
use super::{Actor, Records};
use crate::{
    actors::aiming::{Armed, CLOCK, WEAPON},
    playback::{self, Playback, Start},
    random,
    weapons_ffi::impact,
};
#[cfg(not(feature = "module-tests"))]
use crate::{
    weapons::{actor, cadence},
    weapons_ffi::Services,
};
use core::ptr;

pub(super) struct Gun<'a> {
    pub(super) r: Records<'a>,
    pub(super) actor: Actor,
}

impl Armed for Gun<'_> {
    fn draw(&self) -> u32 {
        random::primary()
    }
    fn select(&self, clip: u32, request: bool) {
        Playback(self.actor.key() + CLOCK).start(self.r, clip, Start::Forward, request.into());
    }
    fn step(&self, elapsed: u32) -> u32 {
        Playback(self.actor.key() + CLOCK).step(self.r, Some(self.actor), elapsed, 0)
    }
    fn bounds(&self, frame: i16) {
        playback::bounds(self.r, self.actor.shape().key(), frame as u32)
    }
    fn cadence(&self, elapsed: u32, commit: bool) -> bool {
        let a = self.actor.key();
        #[cfg(not(feature = "module-tests"))]
        let reply = cadence::update(
            self.r,
            &Services::<false>,
            a + WEAPON,
            elapsed as u16,
            self.actor,
            0,
            commit.into(),
        );
        #[cfg(feature = "module-tests")]
        let reply = crate::module_tests::shots::check_weapon(a + WEAPON, elapsed, a, commit);
        reply != 0
    }
    fn fire(&self) {
        let a = self.actor.key();
        #[cfg(not(feature = "module-tests"))]
        actor::fire(self.r, &Services::<false>, a + WEAPON, self.actor, a, true);
        #[cfg(feature = "module-tests")]
        crate::module_tests::shots::fire_weapon(a + WEAPON, a);
    }
    fn impact(&self, selector: u8, mask: u8) {
        // SAFETY: the live owner supplies the default impact position.
        unsafe { impact::emit(self.r, self.actor, selector, ptr::null(), mask.into(), 0) }
    }
}
