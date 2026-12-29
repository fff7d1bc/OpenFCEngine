//! A keyboard press owns its release, including a release after Alt
//! changes. The physical pointer never warps to a keyboard selection.
use super::{Catalogue, Menu, Point, Records, Scene, district::Hit, layout::*};
use crate::input::scan::{Modifiers, Scan};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Pointer {
    Move(Point),
    Hover(Point),
    Press(Point),
    Release(Point),
    Hold(bool),
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Maps {
    Scan,
    Select(usize),
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Chime {
    Click,
    Mode,
}

/// Finish the menu decision before calling the input adapter, scanner
/// or mixer. A callback can start a new visit without borrowing this one.
#[derive(Default, Debug)]
pub struct Response {
    pub handled: bool,
    pub keyboard: Option<bool>,
    pub maps: Option<Maps>,
    pub sound: Option<Chime>,
    pub pointer: Option<Pointer>,
    pub shortcut: bool,
    pub highlight: Option<(usize, Point)>,
}

impl Response {
    fn handled() -> Self {
        Self {
            handled: true,
            ..Self::default()
        }
    }
}

pub fn column(id: usize) -> usize {
    match id {
        NEW..=QUIT | REPLAYS | NETWORK => 0,
        LEVEL_DOWN | LEVEL_UP => 3,
        EQUIPMENT..REFRESH => 2 + (id - EQUIPMENT) / GEAR,
        _ => 1,
    }
}

impl Layout {
    pub fn available(&self, id: usize) -> bool {
        self.buttons[id].enabled
            && match id {
                NETWORK => false, // A mouse click can still explain local play.
                LEVEL_DOWN => self.level > 1,
                LEVEL_UP => self.level < self.maximum || self.wrap,
                _ => true,
            }
    }

    /// Down each column first. The last weapon's lower arrow precedes
    /// the difficulty selector even though it sits three pixels below it.
    fn order(&self, id: usize) -> (usize, bool, i32, i32, usize) {
        let gear = (EQUIPMENT..REFRESH).contains(&id);
        let difficulty = gear && (id - EQUIPMENT) % GEAR >= WEAPON_ARROWS;
        let p = self.buttons[id].center;
        (column(id), difficulty, p.y, p.x, id)
    }

    fn neighbour(&self, from: Option<usize>, backwards: bool) -> Option<usize> {
        let before = |a, b| {
            if backwards {
                self.order(a) > self.order(b)
            } else {
                self.order(a) < self.order(b)
            }
        };
        let mut edge = None;
        let mut next = None;
        for id in (0..ACTIONS).filter(|&id| self.available(id)) {
            if edge.is_none_or(|old| before(id, old)) {
                edge = Some(id)
            }
            if from.is_some_and(|start| before(start, id)) && next.is_none_or(|old| before(id, old))
            {
                next = Some(id)
            }
        }
        next.or(edge)
    }
}

impl Menu {
    fn choose(&mut self, out: &mut Response, maps: Catalogue, index: usize) {
        if index >= maps.count {
            return;
        }
        self.first = index / PAGE * PAGE;
        self.focus = Some(ROW + index - self.first);
        out.maps = Some(Maps::Select(index));
    }

    pub fn refreshed(&mut self, maps: Catalogue) {
        self.custom_focus(maps);
        self.focus = Some(REFRESH);
    }

    fn activate(&mut self, out: &mut Response, maps: Catalogue, id: usize, key: bool) {
        match id {
            REPLAYS => self.replay_pending = true,
            REFRESH => out.maps = Some(Maps::Scan),
            PREV => {
                if let Some(index) = self.first.checked_sub(PAGE) {
                    self.choose(out, maps, index)
                }
            }
            NEXT => self.choose(out, maps, self.first + PAGE),
            ROW.. => {
                self.choose(out, maps, self.first + id - ROW);
                if key {
                    self.focus = Some(START)
                }
            }
            _ => return,
        }
        out.sound = Some(if id == REPLAYS {
            Chime::Click
        } else {
            Chime::Mode
        });
    }

    pub fn wheel(&mut self, r: Records<'_>, scene: Scene, amount: i32) -> Response {
        let maps = scene.maps;
        if !maps.active
            || !self.read(r, scene, Use::Input).is_some_and(|l| l.custom)
            || maps.count == 0
        {
            return Response::default();
        }
        let mut out = Response::handled();
        out.keyboard = Some(true);
        if amount > 0 {
            if let Some(index) = maps.selected.and_then(|i| i.checked_sub(1)) {
                self.choose(&mut out, maps, index);
            }
        } else if amount < 0 {
            self.choose(&mut out, maps, maps.selected.map_or(0, |i| i + 1));
        }
        out
    }

    pub fn key(
        &mut self,
        r: Records<'_>,
        scene: Scene,
        scan: Scan,
        down: bool,
        modifiers: Modifiers,
        mouse_down: bool,
    ) -> Response {
        let mut out = Response::handled();
        if self.replay_pending {
            return out;
        }
        // Open Replays only after releasing Enter or gamepad A. The
        // browser consumes subsequent key releases in its own event loop.
        if self.replay == Some(scan) {
            if !down {
                self.replay = None;
                if self.read(r, scene, Use::Input).is_some() && self.focus == Some(REPLAYS) {
                    self.activate(&mut out, scene.maps, REPLAYS, true);
                }
            }
            return out;
        }
        // Confirming a catalogue row transfers focus to Start. A repeat
        // from the same press must never launch this game.
        if self.confirm == Some(scan) {
            if !down {
                self.confirm = None;
            }
            return out;
        }
        let Some(page) = self.read(r, scene, Use::Input) else {
            return Response::default();
        };
        let arrow = matches!(scan, Scan::LEFT | Scan::RIGHT);
        let start = scan == Scan::EXECUTE;
        let confirm = start || matches!(scan, Scan::RETURN | Scan::KEYPAD_ENTER);
        let scroll = page.custom && matches!(scan, Scan::PAGE_UP | Scan::PAGE_DOWN);
        let own_release = !down && self.held.is_some_and(|(key, _)| key == scan);
        let vertical = matches!(scan, Scan::UP | Scan::DOWN);
        if (confirm && !own_release && modifiers.alt())
            || !(arrow || confirm || scroll || vertical || scan == Scan::TAB)
        {
            return Response::default();
        }
        if !down {
            if let Some((key, p)) = self.held
                && key == scan
            {
                if mouse_down {
                    out.pointer = Some(Pointer::Release(p))
                }
                self.held = None;
            }
            return out;
        }
        if mouse_down {
            return out;
        }
        self.held = None;
        self.keyboard = true;
        out.keyboard = Some(true);
        if start {
            if !page.buttons[START].enabled {
                return out;
            }
            self.focus = Some(START);
            out.shortcut = true;
        }
        if scroll {
            let id = if scan == Scan::PAGE_UP { PREV } else { NEXT };
            if page.buttons[id].enabled {
                self.activate(&mut out, scene.maps, id, true);
            }
            return out;
        }
        if page.custom
            && vertical
            && let Some(id @ ROW..) = self.focus
        {
            let from = self.first + id - ROW;
            let index = if scan == Scan::UP {
                from.checked_sub(1)
            } else {
                Some(from + 1)
            };
            if let Some(index) = index
                && index < scene.maps.count
            {
                self.choose(&mut out, scene.maps, index);
                return out;
            }
        }
        if arrow && page.sky {
            self.focus = Some(if scan == Scan::LEFT {
                LEVEL_DOWN
            } else {
                LEVEL_UP
            });
        } else if !confirm {
            let reverse =
                matches!(scan, Scan::UP | Scan::LEFT) || (scan == Scan::TAB && modifiers.shift());
            let from = self.focus;
            self.focus = page.neighbour(from, reverse);
            // The catalogue is a single control when entered from the
            // page boundary, even if the chosen item is on a later page.
            if page.custom
                && from.is_none_or(|id| id < ROW)
                && self.focus.is_some_and(|id| id >= ROW)
                && let Some(index) = scene.maps.selected
            {
                self.choose(&mut out, scene.maps, index);
            }
        }
        let Some(id) = self.focus.filter(|&id| page.buttons[id].enabled) else {
            return out;
        };
        if page.custom && id >= REFRESH {
            if confirm {
                self.activate(&mut out, scene.maps, id, true);
                self.confirm = Some(scan);
            }
            return out;
        }
        let center = page.buttons[id].center;
        out.highlight = Some((id, center));
        if id == REPLAYS {
            out.pointer = Some(Pointer::Move(Point::default()));
            if confirm {
                self.replay = Some(scan)
            }
        } else if confirm || (arrow && page.sky) {
            self.held = Some((scan, center));
            out.pointer = Some(Pointer::Press(center));
        } else {
            out.pointer = Some(Pointer::Move(center));
        }
        out
    }
    pub fn pointer(
        &mut self,
        r: Records<'_>,
        scene: Scene,
        point: &mut Point,
        event: i32,
        mouse_down: bool,
        now: impl FnOnce() -> u64,
    ) -> Response {
        let mut out = Response::default();
        let Some(page) = self.read(r, scene, Use::Input) else {
            self.pressed = None;
            return out;
        };
        let left = matches!(event, 1 | 2);
        if self.replay_pending {
            *point = Point::default();
            out.handled = left;
            return out;
        }
        if event == 0 {
            if mouse_down && let Some((_, held)) = self.held {
                *point = held;
                return out;
            }
            self.motion.moved(now());
        }
        let mouse = *point;
        if event == 0
            && self.pressed != Some(REPLAYS)
            && self.last_pointer == mouse
            && let Some(id) = self.focus
            && (self.keyboard || (MAP_FIRST..EQUIPMENT).contains(&id))
        {
            *point = if id == REPLAYS {
                Point::default()
            } else {
                page.buttons[id].center
            };
            return out;
        }
        self.last_pointer = mouse;
        self.keyboard = false;
        out.keyboard = Some(false);
        self.focus = None;
        // The fitted host maps the whole left margin to x=0. Exclude
        // this strip even when it touches an enlarged arrow target.
        if mouse.x != 0 {
            self.focus = page.buttons.iter().enumerate().find_map(|(id, t)| {
                (!(MAP_FIRST..EQUIPMENT).contains(&id) && t.enabled && t.hit.contains(mouse))
                    .then_some(id)
            });
            if let Some(id) = self.focus {
                if id != MOVIE {
                    *point = page.buttons[id].center
                }
            } else if !page.custom {
                match page.district_at(r, mouse) {
                    Hit::Outside => (),
                    Hit::Marker(id) if page.buttons[id].enabled => {
                        self.focus = Some(id);
                        *point = page.buttons[id].center;
                    }
                    Hit::Blank | Hit::Marker(_) => *point = Point::default(),
                }
            }
        }
        if event == 1 {
            self.pressed = self.focus;
        }
        let library = self.pressed == Some(REPLAYS);
        if self.focus == Some(REPLAYS) || library {
            *point = Point::default()
        }
        if !left {
            return out;
        }
        if event == 2 {
            if let Some(id) = self.focus
                && self.pressed == Some(id)
                && (library || (page.custom && id >= REFRESH))
            {
                self.activate(&mut out, scene.maps, id, false);
            }
            self.pressed = None;
        }
        if library {
            // Own even a drag away from the library so that the original
            // rejected-click sound cannot play under the overlay.
            out.pointer = Some(Pointer::Hold(event == 1));
            out.handled = true;
        } else {
            // The PC button scan reads the last motion, even on a press.
            out.pointer = Some(Pointer::Hover(*point));
        }
        out
    }
}
