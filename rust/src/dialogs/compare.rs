//! The comparison holds one paused tick. HD size and zoom never change
//! the window. Replay and players using the original display only preview.
use super::{Rect, layout, navigation::shortcut, picture::*};
use crate::{
    input::scan::{Modifiers, Scan},
    profile::settings::FLASH,
    render::{classic, output::Pixels},
};

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Page {
    Bar,
    Settings,
    Picture,
}
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Command {
    Original,
    Hd,
    Settings,
    Save,
    Pair,
    Done,
    Size,
    Aspect,
    Effects,
    Brightness,
    Flash,
    Hide,
    Zoom,
    Undo,
    Back,
    Swap,
    Adjust(Edit),
}
use Command::*;
type Item = (Command, &'static [u8]);
const BAR: &[Item] = &[
    (Original, b"ORIGINAL"),
    (Hd, b"HD VIEW"),
    (Settings, b"SETTINGS"),
    (Save, b"SAVE PNG"),
    (Pair, b"SAVE PAIR"),
    (Done, b"DONE"),
];
const SETTINGS: &[Item] = &[
    (Size, b"RESOLUTION"),
    (Aspect, b"ASPECT RATIO"),
    (Adjust(Edit::Preset), b"HD PRESET"),
    (Adjust(Edit::Hud), b"HUD"),
    (Adjust(Edit::Shadows), b"SHADOWS"),
    (Adjust(Edit::Filter), b"FILTERING"),
    (Adjust(Edit::Upscaling), b"UPSCALING"),
    (Adjust(Edit::Msaa), b"EDGES"),
    (Effects, b"PICTURE OPTIONS"),
    (Zoom, b"ZOOM"),
    (Hide, b"HIDE CONTROLS"),
    (Undo, b"UNDO EDITS"),
    (Back, b"BACK"),
];
const EFFECTS: &[Item] = &[
    (Brightness, b"BRIGHTNESS"),
    (Flash, b"SCREEN FLASH"),
    (Adjust(Edit::Glows), b"SOFT GLOWS"),
    (Adjust(Edit::Lights), b"DYNAMIC LIGHTS"),
    (Adjust(Edit::Actors), b"UNIT LIGHTING"),
    (Adjust(Edit::Barriers), b"WALLS BLOCK LIGHT"),
    (Adjust(Edit::Fire), b"SOFT FIRE EDGES"),
    (Back, b"BACK"),
];
const LEVELS: [&[u8]; 9] = [
    b"-4", b"-3", b"-2", b"-1", b"DEFAULT", b"+1", b"+2", b"+3", b"+4",
];

impl Command {
    pub fn choices(self) -> i32 {
        match self {
            Size => RESOLUTION.len() as i32 - 1,
            Aspect => RATIOS.len() as i32,
            Adjust(Edit::Preset) => 2,
            Adjust(Edit::Upscaling) => TEXTURES.len() as i32,
            Brightness => LEVELS.len() as i32,
            _ => 0,
        }
    }
    pub fn selected(self, pic: Picture) -> i32 {
        match self {
            Size => pic.height - 1,
            Aspect => pic.aspect,
            Adjust(Edit::Preset) => pic.preset(),
            Adjust(Edit::Upscaling) => TEXTURES
                .iter()
                .position(|&i| i == pic.texture)
                .map_or(-1, |i| i as i32),
            Brightness => classic::brightness(pic.look) + 4,
            _ => -1,
        }
    }
    pub fn label(self, index: i32) -> &'static [u8] {
        let i = index as usize;
        match self {
            Size => RESOLUTION[i + 1],
            Aspect => RATIOS[i],
            Adjust(Edit::Preset) => {
                if index == ENHANCED {
                    b"ENHANCED"
                } else {
                    b"CLASSIC"
                }
            }
            Adjust(Edit::Upscaling) => texture_name(TEXTURES[i]),
            Brightness => LEVELS[i],
            _ => b"",
        }
    }
}

#[derive(Clone, Copy)]
pub struct Comparison {
    start: Picture,
    pub hd: Picture,
    pub original: bool,
    pub zoom: bool,
    pub hidden: bool,
    pub preview_only: bool,
    trial: i32,
    pub page: Page,
    pub focus: i32,
    pub picker: i32,
    pub message: Option<&'static [u8]>,
}
impl Comparison {
    pub fn new(mut start: Picture, replay: bool) -> Self {
        let original = start.height == 0;
        if original {
            start.height = 2;
            start.aspect = 1;
            if start.preset() == CLASSIC {
                start.apply(ENHANCED)
            }
        }
        Self {
            start,
            hd: start,
            original,
            zoom: false,
            hidden: false,
            preview_only: replay || original,
            trial: if start.texture == 0 {
                FOUR_X
            } else {
                start.texture
            },
            page: Page::Bar,
            focus: -1,
            picker: -1,
            message: None,
        }
    }
    pub fn original_pic(&self) -> Picture {
        Picture {
            look: self.hd.look & COMFORT,
            ..Picture::default()
        }
    }
    pub fn picture(&self) -> Picture {
        if self.original {
            self.original_pic()
        } else {
            self.hd
        }
    }
    pub fn items(&self) -> &'static [Item] {
        match self.page {
            Page::Bar => BAR,
            Page::Settings => SETTINGS,
            Page::Picture => EFFECTS,
        }
    }
    pub fn current(&self) -> Option<Command> {
        self.items().get(self.focus as usize).map(|p| p.0)
    }
    pub fn disabled(&self, command: Command) -> bool {
        match command {
            Adjust(Edit::Barriers) => !self.hd.receivers(),
            Adjust(Edit::Hud) => self.hd.aspect == 0,
            Flash => self.preview_only,
            _ => false,
        }
    }
    pub fn value(&self, command: Command) -> Option<&'static [u8]> {
        Some(match command {
            Size | Aspect | Brightness => command.label(command.selected(self.hd)),
            Flash => {
                if self.hd.look & FLASH != 0 {
                    b"REDUCED"
                } else {
                    b"NORMAL"
                }
            }
            Zoom => {
                if self.zoom {
                    b"3X"
                } else {
                    b"1X"
                }
            }
            Adjust(edit) => self.hd.value(edit),
            _ => return None,
        })
    }
    fn choose(&mut self, command: Command, index: i32) {
        match command {
            Size => self.hd.height = index + 1,
            Aspect => self.hd.aspect = index,
            Adjust(Edit::Preset) => self.hd.apply(index),
            Adjust(Edit::Upscaling) => self.hd.texture = TEXTURES[index as usize],
            Brightness => self.hd.set_brightness(index - 4),
            _ => {}
        }
        if self.hd.texture != 0 {
            self.trial = self.hd.texture
        }
    }
    pub fn count(&self) -> i32 {
        if self.picker >= 0 {
            self.current().map_or(0, Command::choices) + 1
        } else {
            self.items().len() as i32
        }
    }
    pub fn bounds(&self, output: Pixels) -> Rect {
        let mut b = layout::fit(output);
        if self.page != Page::Bar {
            b.x = 0
        }
        b
    }
    pub fn rect(&self, i: i32) -> Rect {
        if self.picker >= 0 {
            return Rect::new(20, 234 - 17 * self.count() + 34 * i, 248, 29);
        }
        if self.page == Page::Bar {
            let x = [12, 115, 209, 321, 426, 541, 632];
            let j = i as usize;
            return Rect::new(x[j], 432, x[j + 1] - x[j] - 5, 28);
        }
        Rect::new(14, 234 - self.count() * 15 + 30 * i, 264, 26)
    }
    pub fn hit(&self, window: Pixels, output: Pixels, x: f32, y: f32) -> i32 {
        let b = self.bounds(output);
        let x = layout::cell(x.into(), window.w, output.w, b.x, b.w, 640);
        let y = layout::cell(y.into(), window.h, output.h, b.y, b.h, 480);
        (0..self.count())
            .find(|&i| self.rect(i).contains(x.into(), y.into()))
            .unwrap_or(-1)
    }
    fn back(&self) -> Command {
        if self.page == Page::Bar { Done } else { Back }
    }
    fn leave(&mut self) {
        if self.picker >= 0 {
            self.picker = -1
        } else if self.page == Page::Picture {
            self.page = Page::Settings;
            self.focus = SETTINGS
                .iter()
                .position(|p| p.0 == Effects)
                .unwrap_or_default() as i32
        } else {
            self.page = Page::Bar;
            self.focus = -1
        }
    }
    fn step(&mut self, dir: i32) {
        let n = self.count();
        if self.picker >= 0 {
            self.picker = (self.picker + n + dir) % n;
            return;
        }
        if self.focus < 0 {
            self.focus = if dir < 0 { 0 } else { n - 1 }
        }
        for _ in 0..n {
            self.focus = (self.focus + n + dir) % n;
            if !self.disabled(self.items()[self.focus as usize].0) {
                break;
            }
        }
    }
    fn activate(&mut self) -> Option<Command> {
        let Some(command) = self.current() else {
            return Some(Done);
        };
        if self.picker >= 0 {
            if self.picker != self.count() - 1 {
                self.choose(command, self.picker)
            }
            return Some(Back);
        }
        if command.choices() != 0 {
            self.picker = command.selected(self.hd).max(0);
            return None;
        }
        Some(command)
    }
    pub fn wheel(&mut self, y: i32, flipped: bool) {
        if !self.hidden && y != 0 {
            self.step(if (y > 0) ^ flipped { -1 } else { 1 })
        }
    }
    /// Motion carries no button. Any press reveals hidden controls.
    pub fn mouse(&mut self, button: Option<u8>, hit: i32) -> Option<Command> {
        if self.hidden {
            return button.map(|_| Hide);
        }
        match button {
            Some(3) => return Some(self.back()),
            Some(1) | None => {}
            _ => return None,
        }
        if hit < 0 {
            return button.map(|_| if self.page == Page::Bar { Hide } else { Back });
        }
        if self.picker >= 0 {
            self.picker = hit
        } else {
            if self.disabled(self.items()[hit as usize].0) {
                return None;
            }
            self.focus = hit
        }
        button.and_then(|_| self.activate())
    }
    pub fn key(&mut self, key: Scan, mods: Modifiers) -> Option<Command> {
        if shortcut(key, mods) {
            return None;
        }
        if key == Scan::ESCAPE {
            return Some(self.back());
        }
        if self.picker < 0 {
            if key == Scan::TAB {
                return Some(if self.original { Hd } else { Original });
            }
            if let Some(cmd) = hotkey(key, mods.shift()) {
                return (!self.disabled(cmd)).then_some(cmd);
            }
        }
        if self.hidden {
            return Some(Hide);
        }
        match key {
            Scan::UP | Scan::LEFT => self.step(-1),
            Scan::DOWN | Scan::RIGHT => self.step(1),
            Scan::RETURN | Scan::KEYPAD_ENTER => return self.activate(),
            _ => {}
        }
        None
    }
    pub fn change(&mut self, cmd: Command, reverse: bool, unavailable: i32) {
        match cmd {
            Original | Hd => {
                self.original = cmd == Original;
                self.page = Page::Bar;
                self.focus = -1
            }
            Settings => {
                self.hidden = false;
                self.original = false;
                self.page = Page::Settings;
                self.focus = 0
            }
            Effects => {
                self.page = Page::Picture;
                self.focus = 0
            }
            Back => self.leave(),
            Zoom => self.zoom = !self.zoom,
            Hide => self.hidden = !self.hidden,
            Undo => {
                self.hd = self.start;
                self.trial = if self.hd.texture == 0 {
                    FOUR_X
                } else {
                    self.hd.texture
                };
                self.message = Some(b"STARTING SETTINGS RESTORED")
            }
            Flash => self.hd.look ^= FLASH,
            Adjust(_) | Swap => {
                self.original = false;
                if let Adjust(edit) = cmd {
                    self.hd.adjust(edit, reverse, unavailable)
                } else {
                    self.hd.texture = if self.hd.texture == 0 { self.trial } else { 0 }
                }
                if self.hd.texture != 0 {
                    self.trial = self.hd.texture
                }
            }
            Save | Pair | Done | Size | Aspect | Brightness => {}
        }
    }
}
fn hotkey(key: Scan, shift: bool) -> Option<Command> {
    Some(match key.binding() {
        b'1' => Original,
        b'2' => Hd,
        b'P' => {
            if shift {
                Pair
            } else {
                Save
            }
        }
        b'D' => Settings,
        b'Z' => Zoom,
        b' ' => Hide,
        b'R' => Undo,
        b'V' => Swap,
        b'H' => Adjust(Edit::Hud),
        b'S' => Adjust(Edit::Shadows),
        b'T' => Adjust(Edit::Filter),
        b'X' => Adjust(Edit::Upscaling),
        b'M' => Adjust(Edit::Msaa),
        b'G' => Adjust(Edit::Glows),
        b'L' => Adjust(Edit::Lights),
        b'U' => Adjust(Edit::Actors),
        b'B' => Adjust(Edit::Barriers),
        b'F' => Adjust(Edit::Fire),
        _ => return None,
    })
}
