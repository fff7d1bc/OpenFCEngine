//! Only opening input and overlay painting change owners. All other
//! operations become available as their subsystems start. Take a short
//! snapshot before dispatch since the operation can pump a nested menu.
use super::{events::Event, video::Rect, window::Consume};
use core::ffi::{CStr, c_void};

type Handle = *mut c_void;
pub(crate) type Paint = unsafe extern "C" fn(Handle, Handle, *const Rect, i32, i32) -> i32;

#[cfg(feature = "module-tests")]
mod module_tests;
#[cfg(feature = "module-tests")]
pub(crate) use module_tests::*;

#[cfg(not(feature = "module-tests"))]
pub(crate) use desktop::*;

#[cfg(not(feature = "module-tests"))]
mod desktop {
    use super::*;
    use crate::{
        app, exclusive::State, frontend_ffi::desktop as settings, input_ffi::focus,
        mainmenu_ffi as menu, render_ffi::presentation::driver, session_ffi as play,
    };

    #[derive(Clone, Copy, Default)]
    pub(crate) struct Player {
        started: bool,
        renderer: bool,
        playing: bool,
        setup: bool,
        input: bool,
        display: Option<bool>,
        pub opening_input: Option<Consume>,
        pub paint: Option<Paint>,
    }

    fn update<T>(op: impl FnOnce(&mut Player) -> T) -> T {
        static SCREEN: State<Option<Player>> = State::new(None);
        SCREEN
            .try_with(|s| op(s.get_or_insert_default()))
            .expect("nested screen registration")
    }
    pub(crate) fn player() -> Player {
        update(|p| *p)
    }
    pub(crate) fn clear() {
        update(|p| *p = Player::default())
    }
    pub(crate) fn startup() {
        update(|p| p.started = true)
    }
    pub(crate) fn renderer() {
        update(|p| p.renderer = true)
    }
    pub(crate) fn install_play() {
        update(|p| p.playing = true)
    }
    pub(crate) fn filter() {
        update(|p| p.input = true)
    }
    pub(crate) fn display(remember: bool) {
        update(|p| p.display = Some(remember))
    }
    pub(crate) fn setup(paint: Paint) {
        update(|p| {
            p.setup = true;
            p.paint = Some(paint)
        })
    }
    pub(crate) fn replace_paint(next: Option<Paint>) -> Option<Paint> {
        update(|p| core::mem::replace(&mut p.paint, next))
    }
    pub(crate) fn opening(handler: Option<Consume>) {
        update(|p| p.opening_input = handler)
    }

    impl Player {
        pub(crate) fn has_renderer(self) -> bool {
            self.renderer
        }
        pub(crate) unsafe fn accept_renderer(self, renderer: Handle) -> bool {
            // SAFETY: the screen keeps this candidate renderer alive until selection returns.
            !self.renderer || unsafe { driver::fc_scene_accept_renderer(renderer) != 0 }
        }
        pub(crate) fn cursor(self) -> bool {
            self.started && crate::lifecycle::cursor()
        }
        pub(crate) fn poll(self) {
            if self.started {
                app::poll()
            }
        }
        pub(crate) fn has_filter(self) -> bool {
            self.input
        }
        pub(crate) fn filter(self, event: &Event, key: u8) -> Option<bool> {
            // SAFETY: this event lives through synchronous delivery.
            self.input
                .then(|| unsafe { focus::host_input(event, key.into()) != 0 })
        }
        pub(crate) fn mouse(self, x: &mut i32, y: &mut i32, action: i32) -> bool {
            // SAFETY: two independent writable menu coordinates.
            self.setup && unsafe { menu::pointer(x, y, action) != 0 }
        }
        pub(crate) fn wheel(self, steps: i32) {
            if self.setup {
                menu::wheel(steps);
            }
        }
        pub(crate) fn toggle(self) -> bool {
            if self.display.is_none() {
                return false;
            }
            settings::toggle();
            true
        }
        pub(crate) fn settings(self, scale: &CStr, bars: bool, _fullscreen: bool) {
            if self.display == Some(true) {
                settings::remember(scale, bars)
            }
        }
        pub(crate) fn original(self) -> bool {
            !self.playing || play::original_play()
        }
        pub(crate) fn defer(self, flip: bool, unchanged: bool, elapsed: u32) -> Option<bool> {
            self.playing.then(|| play::defer(flip, unchanged, elapsed))
        }
        pub(crate) unsafe fn frame(self, data: *const u8, w: i32, h: i32, pitch: i32) {
            if self.started {
                // SAFETY: publishing the screen lends complete RGB565 rows.
                unsafe { app::frame(data, w, h, pitch, 16) }
            }
        }
        pub(crate) fn scene(self, w: i32, h: i32, ow: i32, oh: i32) -> bool {
            self.playing && play::game(w, h, ow, oh)
        }
        pub(crate) fn has_picture(self) -> bool {
            self.playing
        }
        pub(crate) fn picture(self) -> *const u8 {
            if self.playing {
                crate::pause_ffi::fc_panel_software_picture()
            } else {
                core::ptr::null()
            }
        }
        pub(crate) unsafe fn modal(
            self,
            renderer: Handle,
            texture: Handle,
            fit: &Rect,
            w: i32,
            h: i32,
        ) -> bool {
            // SAFETY: both SDL handles belong to this draw and the viewport is borrowed.
            self.playing
                && unsafe { menu::paint::fc_mainmenu_modal(renderer, texture, fit, w, h) != 0 }
        }
        pub(crate) unsafe fn retire(self, renderer: Handle) {
            if self.setup {
                // SAFETY: setup releases its textures immediately before renderer teardown.
                unsafe { menu::paint::retire(renderer) }
            }
        }
        pub(crate) unsafe fn show(self, renderer: Handle) -> bool {
            if !self.playing {
                return false;
            }
            // SAFETY: the screen thread is presenting its live renderer.
            unsafe { play::pixels(renderer) }
            true
        }
    }
}
