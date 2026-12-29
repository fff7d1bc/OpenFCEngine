//! Setup overlays the live menu. Atlas slots and saved map choices are
//! read on each visit so a switch between the four local layouts cannot
//! leave a keyboard or controller targeting a button on the previous page.
#![forbid(unsafe_code)]
pub mod district;
pub mod driver;
pub mod layout;
pub mod letters;
pub mod motion;
pub mod navigation;

#[cfg(test)]
mod tests;

use crate::{
    input::{scan::Scan, window::MENU_ACTIVE},
    mission::phase::PHASE,
    records::Records,
};
use layout::{Layout, MAP, PAGE, REPLAYS, Use};
use motion::Motion;

pub const CARD: u32 = 0x499a7c;
pub const GOLD: u32 = 0xffbf32;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Point {
    pub x: i32,
    pub y: i32,
}

#[derive(Clone, Copy, Default)]
pub struct Catalogue {
    pub active: bool,
    pub count: usize,
    pub selected: Option<usize>,
}

#[derive(Clone, Copy, Default)]
pub struct Scene {
    pub modal: bool,
    pub maps: Catalogue,
}

pub fn fits(width: i32, height: i32) -> bool {
    width >= 160 && height >= 120
}

#[test]
fn the_smallest_surface_with_room_for_setup() {
    assert!(fits(160, 120));
    assert!(!fits(159, 120));
    assert!(!fits(160, 119));
}

pub fn active(r: Records<'_>) -> bool {
    r.u8(MENU_ACTIVE) != 0 && r.u32(PHASE) == 0 && r.u32(CARD) == 0
}

pub struct Menu {
    pub focus: Option<usize>,
    pub displayed: Option<usize>,
    pub first: usize,
    pub motion: Motion,
    pub labels_unavailable: bool,
    pub replay_pending: bool,
    keyboard: bool,
    held: Option<(Scan, Point)>,
    last_pointer: Point,
    pressed: Option<usize>,
    confirm: Option<Scan>,
    replay: Option<Scan>,
}

impl Menu {
    pub const fn new() -> Self {
        Self {
            focus: None,
            displayed: None,
            first: 0,
            motion: Motion::new(),
            labels_unavailable: false,
            replay_pending: false,
            keyboard: false,
            held: None,
            last_pointer: Point { x: -1, y: -1 },
            pressed: None,
            confirm: None,
            replay: None,
        }
    }

    pub fn blur(&mut self) {
        self.motion = Motion::new();
        self.pressed = None;
        self.keyboard = false;
        self.held = None;
        self.replay = None;
        self.replay_pending = false;
        self.confirm = None;
        self.last_pointer = Point { x: -1, y: -1 };
    }

    pub fn custom_focus(&mut self, maps: Catalogue) {
        self.first = maps.selected.unwrap_or_default() / PAGE * PAGE;
        self.pressed = None;
        self.focus = Some(MAP);
    }

    pub fn read(&mut self, r: Records<'_>, scene: Scene, purpose: Use) -> Option<Layout> {
        let layout = Layout::read(r, scene, purpose, self.first, self.labels_unavailable)?;
        // A nested dialog may repaint disabled buttons without changing
        // setup focus. Only a return to the menu can discard that focus.
        if purpose != Use::Backdrop && self.focus.is_some_and(|id| !layout.buttons[id].enabled) {
            self.focus = None;
        }
        Some(layout)
    }

    pub fn take_replays(&mut self, r: Records<'_>, scene: Scene) -> bool {
        core::mem::take(&mut self.replay_pending)
            && self
                .read(r, scene, Use::Input)
                .is_some_and(|l| l.buttons[REPLAYS].enabled)
    }

    pub fn replay_target(
        &mut self,
        r: Records<'_>,
        scene: Scene,
        loaded: bool,
        finished: bool,
    ) -> Option<Point> {
        let purpose = if loaded && finished {
            Use::ReplayQuit
        } else {
            Use::Input
        };
        let page = self.read(r, scene, purpose)?;
        let id = if finished {
            layout::QUIT
        } else if loaded {
            layout::START
        } else {
            layout::LOAD
        };
        let target = page.buttons[id];
        target.enabled.then_some(target.center)
    }
}
