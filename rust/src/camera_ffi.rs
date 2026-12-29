//! The visit owns the live and replay choices. The game samples one
//! player's settings at a time, before any camera callbacks.
use crate::actors::Actor;
use crate::camera::{self, Options, View};
use crate::geometry::Vec3;
use crate::records::Records;
#[cfg(feature = "module-tests")]
use crate::records::enter;

#[cfg(not(feature = "module-tests"))]
use crate::{camera::preferences::Preferences, exclusive::State};
#[cfg(not(feature = "module-tests"))]
static CHOICES: State<Preferences> = State::new(Preferences::NEW);
#[cfg(not(feature = "module-tests"))]
pub(crate) fn preferences<T>(f: impl FnOnce(&mut Preferences) -> T) -> T {
    CHOICES
        .try_with(f)
        .expect("nested camera preference update")
}

/// Preference dialogs must never start a save draft with the other
/// machine's camera choices, including during a paused visit.
#[cfg(not(feature = "module-tests"))]
pub(crate) fn fc_camera_get(player: u32) -> Options {
    preferences(|p| p.profile(player))
}
#[cfg(not(feature = "module-tests"))]
pub(crate) fn fc_camera_set(player: u32, options: Options) {
    preferences(|p| p.set(player, options))
}
#[cfg(not(feature = "module-tests"))]
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_camera_edits() -> i32 {
    i32::from(preferences(Preferences::take_edits))
}

#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_camera_get(player: u32) -> Options;
    fn fc_camera_remember(player: u32, mode: u32);
}

pub struct Host<'a>(pub Records<'a>);
impl camera::Host for Host<'_> {
    fn create(&mut self) -> u32 {
        View::create(self.0, crate::mission_ffi::allocate)
    }
    fn options(&mut self, index: u8) -> Options {
        #[cfg(not(feature = "module-tests"))]
        {
            preferences(|p| p.get(index.into()))
        }
        #[cfg(feature = "module-tests")]
        // SAFETY: indices were checked by Options::load. The result is a
        // copy of four single-byte fields, in host order.
        unsafe {
            fc_camera_get(index.into())
        }
    }
    fn remember(&mut self, index: u8, mode: u8) {
        #[cfg(not(feature = "module-tests"))]
        if !crate::render_ffi::wide::running() {
            preferences(|p| p.remember(index, mode));
        }
        #[cfg(feature = "module-tests")]
        // SAFETY: the manual camera cycle has validated slot and mode.
        unsafe {
            fc_camera_remember(index.into(), mode.into())
        }
    }
    fn random(&mut self) -> u32 {
        #[cfg(feature = "module-tests")]
        if let Some(draw) = crate::module_tests::camera::hooks().draw {
            return draw();
        }
        crate::random::primary()
    }
    fn ray(&mut self, start: Vec3, end: Vec3, hit: Option<&mut Vec3>) -> u32 {
        crate::terrain_ffi::ray(self.0, start, end, true, hit)
    }
}

pub fn update(r: Records<'_>, body: Actor, elapsed: u32, steps: u32) {
    #[cfg(feature = "module-tests")]
    if let Some(callback) = crate::module_tests::camera::hooks().update {
        callback(body.key(), elapsed, steps);
        return;
    }
    camera::update(r, &mut Host(r), body, elapsed, steps);
}

// SAFETY for the entry points below: the simulation thread owns the
// record directory. Setup registers the actor, player and selected view
// before per-tick operations begin.
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_sample_latch(buttons: u32, key: u32) {
    unsafe { enter(|r| crate::input::Latch::sample_at(r, buttons, key)) }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_select_camera(slot: u32) {
    unsafe { enter(|r| View::select(r, slot)) };
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_frame_players() {
    unsafe { enter(camera::frame_players) }
}
