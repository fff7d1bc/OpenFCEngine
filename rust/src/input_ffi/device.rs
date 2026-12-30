//! Dispatch one SDL event synchronously. A filter may unregister itself
//! or pump a nested menu. Never hold a callback-table borrow across it.
use super::with;
use crate::{
    input::device::{self, Command, Event, Filter, Pointer, Target},
    sdl_ffi::{
        callbacks::player,
        events::{self, Event as Raw},
        screen,
    },
};

pub(super) fn physical(raw: &Raw) -> Option<Event> {
    let kind = raw.kind();
    Some(match kind {
        events::QUIT => Event::Quit,
        events::KEY_DOWN | events::KEY_UP => {
            let (scan, modifiers, repeat) = raw.keyboard()?;
            Event::Key {
                scan,
                modifiers,
                repeat,
                down: kind == events::KEY_DOWN,
            }
        }
        events::MOTION => Event::Motion,
        events::MOUSE_DOWN | events::MOUSE_UP => Event::Button {
            button: raw.mouse_button()?.0.into(),
            down: kind == events::MOUSE_DOWN,
        },
        events::WHEEL => {
            let (steps, flipped) = raw.wheel()?;
            Event::Wheel { steps, flipped }
        }
        _ if raw.is_window() => Event::Window {
            redraw: matches!(
                kind,
                events::RESIZED | events::PIXELS_CHANGED | events::EXPOSED
            ),
        },
        _ => return None,
    })
}

struct Host<'a>(&'a Raw);
impl Target for Host<'_> {
    fn filter(&self, key: u8) -> Filter {
        match player().filter(self.0, key) {
            Some(true) => Filter::Consumed,
            Some(false) if player().has_filter() => Filter::Passed,
            _ => Filter::Absent,
        }
    }
    fn position(&self, action: Pointer) -> (i32, i32, bool) {
        let code = match action {
            Pointer::Move => 0,
            Pointer::Press => 1,
            Pointer::Release => 2,
            Pointer::Other => 3,
        };
        let (x, y) = self
            .0
            .motion()
            .or_else(|| self.0.mouse_button().map(|(_, x, y)| (x, y)))
            .expect("pointer event");
        let (mut x, mut y) = screen::pointer(x, y);
        let handled = player().mouse(&mut x, &mut y, code)
            || with(|d| d.results.as_mut().is_some_and(|b| b.pointer(action, x, y)));
        (x, y, handled)
    }
    fn request_close(&self) -> bool {
        with(|desktop| {
            if !desktop.active() {
                return false;
            }
            desktop.close();
            true
        })
    }
    fn key(&self, key: u8, down: bool) {
        with(|d| d.key(key, down));
    }
    fn pointer(&self, code: u32, x: i32, y: i32) {
        with(|d| d.pointer(code, x, y));
    }
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_screen_event"))]
pub(crate) extern "C" fn dispatch(event: Raw) {
    let Some(input) = physical(&event) else {
        return;
    };
    match device::route(&Host(&event), input) {
        Command::Done => {}
        #[cfg(not(feature = "module-tests"))]
        Command::Exit => crate::app::terminate(0),
        #[cfg(feature = "module-tests")]
        Command::Exit => {
            unsafe extern "C" {
                fn fc_exit_player(status: i32) -> !;
            }
            // SAFETY: a quit before a game window is bound exits immediately.
            unsafe { fc_exit_player(0) }
        }
        Command::Toggle => screen::toggle(),
        Command::NextScale => screen::next_scale(),
        Command::Invalidate => screen::invalidate(),
        Command::Wheel(steps) => player().wheel(steps),
    }
}
