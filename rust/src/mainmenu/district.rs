//! A map marker includes adjacent coastlines and its backing plate.
//! Measure its green channel against the matching plate before deciding
//! which district a mouse or stick actually selected.
use super::{
    GOLD, Point, Records,
    layout::{EQUIPMENT, Layout, MAP_FIRST, picture},
};
use crate::render::{RGB565, bitmap, surface::Surface};

pub struct District {
    marker: Surface,
    base: Surface,
    offset: Point,
    shift: u32,
}

fn image(r: Records<'_>, key: u32) -> Option<Surface> {
    let surface = bitmap::surface(r, key)?;
    (surface.layout.width <= 640 && surface.layout.height <= 480).then_some(surface)
}

impl Layout {
    pub fn district(&self, r: Records<'_>, id: usize) -> Option<District> {
        if self.panel == 0 || !(MAP_FIRST..EQUIPMENT).contains(&id) {
            return None;
        }
        let hit = self.buttons[id].hit;
        let marker = image(r, self.markers[id - MAP_FIRST])?;
        let base = image(r, picture(r, r.u32(self.panel + 8)))?;
        let x = hit.x.checked_sub(r.u32(self.panel) as i32)?;
        let y = hit.y.checked_sub(r.u32(self.panel + 4) as i32)?;
        if hit.width != marker.layout.width
            || hit.height != marker.layout.height
            || x < 0
            || y < 0
            || x > base.layout.width - hit.width
            || y > base.layout.height - hit.height
        {
            return None;
        }
        let shift = if r.u8(RGB565) != 0 { 6 } else { 5 };
        Some(District {
            marker,
            base,
            offset: Point { x, y },
            shift,
        })
    }

    /// Retain the first highest score. A blank corner inside a marker
    /// suppresses a legacy click through the underlying button.
    pub fn district_at(&self, r: Records<'_>, point: Point) -> Hit {
        let mut found = Hit::Outside;
        let mut best = 0;
        for id in MAP_FIRST..EQUIPMENT {
            let hit = self.buttons[id].hit;
            if !hit.contains(point) {
                continue;
            }
            if found == Hit::Outside {
                found = Hit::Blank
            }
            let score = self
                .district(r, id)
                .map_or(1, |d| d.ink(r, point.x - hit.x, point.y - hit.y));
            if score > best {
                best = score;
                found = Hit::Marker(id);
            }
        }
        found
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Hit {
    Outside,
    Blank,
    Marker(usize),
}

impl District {
    fn sample(&self, r: Records<'_>, x: i32, y: i32) -> u32 {
        if x < 0 || y < 0 || x >= self.marker.layout.width || y >= self.marker.layout.height {
            return 0;
        }
        let pixel = |s: Surface, x: i32, y: i32| u32::from(r.u16(s.row(y as u32) + 2 * x as u32));
        let color = pixel(self.marker, x, y);
        let green = (color >> self.shift) & 31;
        if green < 9 || green <= color & 31 || green <= color >> (self.shift + 5) {
            return 0;
        }
        let backing = (pixel(self.base, x + self.offset.x, y + self.offset.y) >> self.shift) & 31;
        if green.abs_diff(backing) >= 3 {
            green
        } else {
            0
        }
    }

    /// Bridge a single missing sample along the coast. Horizontal
    /// neighbours win when both pairs would bridge the same gap.
    pub fn ink(&self, r: Records<'_>, x: i32, y: i32) -> u32 {
        let here = self.sample(r, x, y);
        if here != 0 {
            return here;
        }
        let left = self.sample(r, x - 1, y);
        if left != 0 && self.sample(r, x + 1, y) != 0 {
            return left;
        }
        let above = self.sample(r, x, y - 1);
        if above != 0 && self.sample(r, x, y + 1) != 0 {
            above
        } else {
            0
        }
    }

    pub fn color(&self, r: Records<'_>, x: i32, y: i32, selected: bool) -> u32 {
        let green = self.ink(r, x, y);
        if green == 0 {
            return 0;
        }
        if [(x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)]
            .into_iter()
            .any(|(x, y)| self.ink(r, x, y) == 0)
        {
            return 0xff00_0000 | GOLD;
        }
        if selected {
            0
        } else {
            0xff00_0000 | ((85 + 5 * green) << 16) | ((21 + 4 * green) << 8) | green
        }
    }
}
pub fn label(campaign: bool, slot: usize) -> &'static core::ffi::CStr {
    if campaign {
        [
            c"GRIFFITH PARK",
            c"ZUMA BEACH",
            c"LA BREA TAR PITS",
            c"VENICE BEACH",
            c"HELL'S GATE PRISON",
            c"STUDIO CITY",
            c"LAX SPACEPORT",
            c"LONG BEACH",
        ]
        .get(slot)
        .copied()
        .unwrap_or(c"CRIME WAR")
    } else {
        [
            c"PROVING GROUND",
            c"URBAN JUNGLE",
            c"HOLLYWOOD KEYS",
            c"VENICE BEACH",
            c"LA CANTINA",
            c"BUG HUNT",
        ]
        .get(slot)
        .copied()
        .unwrap_or(c"PRECINCT ASSAULT")
    }
}
