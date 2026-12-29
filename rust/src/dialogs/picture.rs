//! Display and the paused comparison edit the same draft. The preset
//! ignores brightness, flash comfort and the setup menu's graphics bit.
use crate::profile::settings::{
    AA, ACTORS, BARRIERS, BRIGHTNESS, DYNAMIC, FIRE, FLASH, GLOW, HUD, SHADOW, SMOOTH,
};

pub const RESOLUTION: [&[u8]; 4] = [b"480P ORIGINAL", b"720P HD", b"1080P HD", b"2160P HD"];
pub const RATIOS: [&[u8]; 3] = [b"4:3", b"16:9", b"16:10"];
pub const TEXTURES: [i32; 4] = [0, 2, 3, 4];
pub const CLASSIC: i32 = 0;
pub const ENHANCED: i32 = 1;
pub const FOUR_X: i32 = 3;
pub const COMFORT: i32 = FLASH | BRIGHTNESS;
const EFFECTS: i32 = GLOW | DYNAMIC | ACTORS | BARRIERS | FIRE;
const GAME: i32 = HUD | SHADOW | SMOOTH | AA | EFFECTS;
const ENHANCED_BITS: i32 = 1 | HUD | SHADOW | EFFECTS;

pub fn texture_name(id: i32) -> &'static [u8] {
    match id {
        1 => b"PC 16-BIT",
        2 => b"2X",
        3 => b"4X",
        4 => b"4X SHARPENED",
        _ => b"OFF",
    }
}
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Edit {
    Preset,
    Hud,
    Shadows,
    Filter,
    Upscaling,
    Msaa,
    Glows,
    Lights,
    Actors,
    Barriers,
    Fire,
}
#[repr(C)]
#[derive(Default, Clone, Copy, PartialEq, Eq, Debug)]
pub struct Picture {
    pub height: i32,
    pub aspect: i32,
    pub look: i32,
    pub texture: i32,
}
impl Picture {
    pub fn preset(self) -> i32 {
        match (self.look & GAME, self.texture) {
            (0, 0) => CLASSIC,
            (bits, FOUR_X) if bits == ENHANCED_BITS & GAME => ENHANCED,
            _ => -1,
        }
    }
    pub fn label(self) -> &'static [u8] {
        match self.preset() {
            CLASSIC => b"CLASSIC",
            ENHANCED => b"ENHANCED",
            _ => b"CUSTOM",
        }
    }
    pub fn apply(&mut self, preset: i32) {
        self.look &= COMFORT;
        if preset == ENHANCED {
            self.look |= ENHANCED_BITS;
            self.texture = FOUR_X
        } else {
            self.texture = 0
        }
    }
    pub fn set_brightness(&mut self, level: i32) {
        if (-4..=4).contains(&level) {
            let code = if level < 0 { 4 - level } else { level };
            self.look = (self.look & !BRIGHTNESS) | (code << 20)
        }
    }
    pub fn receivers(self) -> bool {
        self.look & (DYNAMIC | ACTORS) != 0
    }
    pub fn adjust(&mut self, edit: Edit, reverse: bool, unavailable: i32) {
        match edit {
            Edit::Preset => self.apply(if self.preset() == CLASSIC {
                ENHANCED
            } else {
                CLASSIC
            }),
            Edit::Hud => self.look ^= HUD,
            Edit::Shadows => self.look ^= SHADOW,
            Edit::Filter => self.look ^= SMOOTH,
            Edit::Upscaling => {
                // The diagnostic 16-bit path is not a user-facing choice.
                loop {
                    self.texture = (self.texture + if reverse { 4 } else { 6 }) % 5;
                    if TEXTURES.contains(&self.texture) {
                        break;
                    }
                }
            }
            Edit::Msaa if unavailable & AA == 0 || self.look & AA != 0 => self.look ^= AA,
            Edit::Glows => self.look ^= GLOW,
            Edit::Lights => self.look ^= DYNAMIC,
            Edit::Actors => self.look ^= ACTORS,
            Edit::Barriers if self.receivers() => self.look ^= BARRIERS,
            Edit::Fire => self.look ^= FIRE,
            Edit::Barriers | Edit::Msaa => {}
        }
    }
    pub fn value(self, edit: Edit) -> &'static [u8] {
        let on = |mask| self.look & mask != 0;
        let toggle = |mask| -> &'static [u8] { if on(mask) { b"ON" } else { b"OFF" } };
        match edit {
            Edit::Preset => self.label(),
            Edit::Hud => {
                if on(HUD) {
                    b"EDGES"
                } else {
                    b"CENTER"
                }
            }
            Edit::Shadows => {
                if on(SHADOW) {
                    b"SURFACE"
                } else {
                    b"CLASSIC"
                }
            }
            Edit::Filter => {
                if on(SMOOTH) {
                    b"SOFT"
                } else {
                    b"ORIGINAL"
                }
            }
            Edit::Upscaling => texture_name(self.texture),
            Edit::Msaa => {
                if on(AA) {
                    b"4X MSAA"
                } else {
                    b"ORIGINAL"
                }
            }
            Edit::Glows => toggle(GLOW),
            Edit::Lights => toggle(DYNAMIC),
            Edit::Actors => toggle(ACTORS),
            Edit::Barriers => toggle(BARRIERS),
            Edit::Fire => toggle(FIRE),
        }
    }
}
