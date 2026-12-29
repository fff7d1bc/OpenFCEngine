//! Camera-space choices common to the SDL GPU and GL renderers. Selection
//! depends on the requested preview style, independently of the camera's
//! original style.
use super::camera::{Camera, Draw, Presentation, Texture, View};
use super::classic::brightness;
use crate::profile::settings::{ACTORS, BARRIERS, DYNAMIC, FIRE, GLOW};

const RIGHT: i32 = 2;
const EXPANDED: i32 = 1;

impl Presentation {
    pub fn viewport(self) -> [i32; 4] {
        let w = self.view_width();
        [if self.view == RIGHT { w } else { 0 }, 0, w, self.height]
    }
    pub fn clip(self) -> [i32; 4] {
        let [x, _, w, h] = self.viewport();
        if self.aspect == EXPANDED {
            return [x, 0, w, h];
        }
        // As in lroundf, round the single-precision product only after
        // scaling it. These are nonnegative lengths in drawable pixels.
        let scale = self.scale();
        let pixels = |units: i32| (f64::from(units as f32 * scale) + 0.5) as i32;
        let width = pixels(self.source_extent());
        let height = pixels(1920);
        [x + (w - width) / 2, (h - height) / 2, width, height]
    }
    /// The two halves of the radio banner meet at the split even if one
    /// camera shows a fitted tactical map. Other HUD groups use its clip.
    pub fn hud(self, hud: i32) -> (bool, f32) {
        let seam = self.view != 0 && matches!(hud, -2 | 2);
        let edge = if seam {
            hud / 2
        } else if self.edge_hud != 0 && self.aspect == EXPANDED {
            hud
        } else {
            0
        };
        let divisor = if self.view == 0 { 6. } else { 12. };
        let margin = ((3 * self.width - 4 * self.height) as f32 / divisor).max(0.);
        (seam, margin * edge as f32)
    }
    pub fn midtones(self) -> f32 {
        brightness(self.details) as f32 * 0.125
    }
    pub fn surface_flags(self) -> i32 {
        i32::from(self.details & GLOW != 0) | (i32::from(self.details & FIRE != 0) << 1)
    }
    pub fn receivers(self) -> i32 {
        i32::from(self.details & DYNAMIC != 0) | (i32::from(self.details & ACTORS != 0) << 1)
    }
    pub fn lighting(self, camera: &Camera) -> i32 {
        if camera.lamp_count == 0 {
            return 0;
        }
        let receivers = self.receivers();
        if receivers != 0 && !camera.walls.is_null() && self.details & BARRIERS != 0 {
            receivers | 4
        } else {
            receivers
        }
    }
}
impl Camera {
    pub fn lit_faces(&self, flags: i32) -> u32 {
        let terrain = if flags & 1 != 0 { self.lit_terrain } else { 0 };
        let units = if flags & 2 != 0 { self.lit_units } else { 0 };
        terrain.wrapping_add(units)
    }
}
impl<'a> View<'a> {
    pub fn draw(&self, i: usize) -> &'a Draw {
        let slot = if self.order.is_empty() {
            i
        } else {
            usize::from(self.order[i])
        };
        &self.draws[slot]
    }
    /// The multisample pass ends at the final polygon in paint order.
    /// Leave text and any other sharp tail for the single-sample pass.
    pub fn resolve_at(&self, format: Presentation, aa: bool) -> usize {
        if !aa || format.antialias == 0 {
            return 0;
        }
        let mut end = self.draws.len();
        while end != 0 && self.draw(end - 1).polygon == 0 {
            end -= 1
        }
        end
    }
    /// A shared sheet can change between decoding the two views. The
    /// left snapshot then needs an independent enlarged texture.
    pub fn distinct(&self, page: &Texture) -> bool {
        self.textures.iter().any(|other| {
            other.in_world != 0
                && other.serial != 0
                && other.sheet == page.sheet
                && other.serial != page.serial
        })
    }
}
impl Texture {
    pub fn matches(&self, serial: u64, mode: i32, requested: i32) -> bool {
        self.serial != 0 && self.serial == serial && mode == requested
    }
}
