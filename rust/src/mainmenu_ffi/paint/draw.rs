//! Scale both edges independently. Keep the 640 by 480 menu coordinates
//! for hit testing even when the drawable is larger or has side bars.
use super::*;

pub(super) fn box_at(x: i32, y: i32, w: i32, h: i32) -> FRect {
    FRect {
        x: x as f32,
        y: y as f32,
        w: w as f32,
        h: h as f32,
    }
}

pub(super) fn borders(canvas: &Canvas, fit: Frame, w: i32, h: i32) {
    let old = canvas.color();
    canvas.ink(0);
    canvas.spans(&[
        box_at(0, 0, fit.x, h),
        box_at(fit.x + fit.w, 0, w - fit.x - fit.w, h),
        box_at(0, 0, w, fit.y),
        box_at(0, fit.y + fit.h, w, h - fit.y - fit.h),
    ]);
    canvas.set_color(old);
}

impl Screen<'_> {
    fn x(&self, x: i32) -> i32 {
        self.fit.x + menu_edge(x, 640, self.fit.w)
    }
    fn y(&self, y: i32) -> i32 {
        self.fit.y + menu_edge(y, 480, self.fit.h)
    }
    pub(super) fn area(&self, x: i32, y: i32, w: i32, h: i32) -> FRect {
        let left = self.x(x);
        let top = self.y(y);
        box_at(left, top, self.x(x + w) - left, self.y(y + h) - top)
    }
    pub(super) fn fill(&self, x: i32, y: i32, w: i32, h: i32, color: u32) {
        self.canvas.ink(color);
        self.canvas.fill(self.area(x, y, w, h));
    }
    pub(super) fn outline(&self, hit: Rect) {
        let mut area = self.area(hit.x, hit.y, hit.width, hit.height);
        self.canvas.ink(GOLD);
        for _ in 0..(self.fit.h / 360).max(1) {
            self.canvas.frame(area);
            area.x += 1.0;
            area.y += 1.0;
            area.w -= 2.0;
            area.h -= 2.0;
        }
    }

    /// The two lower equipment panels animate independently. Extend the
    /// bare metal between those panels and the grips, never an icon.
    pub(super) fn extend(&self) {
        let gap = self.fit.x;
        if gap < 1 {
            return;
        }
        let width = self.width;
        let grip = self.x(59) - gap;
        let stripe = self.x(26) - gap;
        let seam = self.y(324);
        for right in [false, true] {
            let outer = if right { width - gap - self.fit.w } else { gap };
            let source = box_at(if right { 581 } else { 0 }, 0, 59, 324);
            let dest = box_at(
                if right { width - grip } else { 0 },
                self.fit.y,
                grip,
                seam - self.fit.y,
            );
            self.canvas.background(source, dest);
            let top = if right { self.x(581) } else { grip };
            let bottom = if right { width - outer } else { 0 };
            for (start, source, y, h) in [
                (top, box_at(245, 0, 26, 324), self.fit.y, seam - self.fit.y),
                (bottom, box_at(245, 0, 26, 156), seam, self.y(480) - seam),
            ] {
                let end = start + outer;
                for x in (start..end).step_by(stripe as usize) {
                    self.canvas
                        .background(source, box_at(x, y, stripe.min(end - x), h));
                }
            }
        }
    }

    pub(super) fn grips(&self) {
        let w = self.x(59) - self.fit.x;
        let h = self.y(324) - self.fit.y;
        self.canvas.shade(
            0x99000416,
            &[
                box_at(0, self.fit.y, w, h),
                box_at(self.width - w, self.fit.y, w, h),
            ],
        );
    }

    pub(super) fn band(&self, area: FRect, selected: bool, muted: bool) {
        for i in 0..area.h as i32 {
            let row = letters::band(area.h, i, selected, muted);
            let line = |border: i32, color: u32| {
                let inset = border as f32;
                self.canvas.ink(color);
                self.canvas.line(
                    area.x + inset,
                    area.x + area.w - inset - 1.0,
                    area.y + i as f32,
                );
            };
            line(row.edge, row.rim);
            if let Some((inset, color)) = row.center {
                line(inset, color);
            }
        }
    }

    pub(super) fn font(&self, images: &mut Images) -> bool {
        if images.renderer != self.canvas.id() {
            images.clear(self.canvas);
            images.renderer = self.canvas.id();
        }
        let cell = ((self.fit.h * 11 + 240) / 480).clamp(10, 96);
        if images.font.is_some() && images.cell == cell {
            return true;
        }
        let height = letters::ALPHABET.len().div_ceil(10) as i32 * cell;
        let texture = self
            .canvas
            .upload(cell * 10, height, Filter::Linear, |pixels, pitch| {
                letters::rasterize(pixels, pitch, cell as usize);
                true
            });
        if texture.is_none() {
            return false;
        }
        self.canvas.discard(&mut images.font);
        images.font = texture;
        images.cell = cell;
        true
    }

    pub(super) fn district(
        &self,
        r: Records<'_>,
        layout: &Layout,
        id: usize,
        images: &mut Images,
    ) -> bool {
        let marker = layout.markers[id - MAP_FIRST];
        let selected = id == MAP_FIRST + layout.map;
        // Venice Beach reuses its marker over different backgrounds.
        let key = (marker, layout.panel, selected);
        let hit = layout.buttons[id].hit;
        if images.marker.is_none() || images.key != key {
            let Some(district) = layout.district(r, id) else {
                return false;
            };
            let texture =
                self.canvas
                    .upload(hit.width, hit.height, Filter::Nearest, |pixels, pitch| {
                        for y in 0..hit.height {
                            for x in 0..hit.width {
                                pixels[y as usize * pitch + x as usize] =
                                    district.color(r, x, y, selected);
                            }
                        }
                        true
                    });
            self.canvas.discard(&mut images.marker);
            images.key = key;
            images.marker = texture;
        }
        let dest = self.area(hit.x, hit.y, hit.width, hit.height);
        images
            .marker
            .as_ref()
            .is_some_and(|texture| self.canvas.image(texture, None, dest))
    }
}

pub(super) struct Font<'a> {
    pub texture: &'a Texture,
    pub cell: i32,
}
fn round(v: f64) -> i32 {
    (v + if v < 0.0 { -0.5 } else { 0.5 }) as i32
}

impl Font<'_> {
    pub(super) fn label(
        &self,
        screen: &Screen<'_>,
        at: Point,
        size: (i32, i32),
        center: bool,
        name: &[u8],
        color: u32,
    ) {
        if name.is_empty() {
            return;
        }
        let (width, h) = size;
        screen.canvas.tint(self.texture, color);
        let count = name.len() as f32;
        let step = (width as f32 / count).min(h as f32 * 1.25) * screen.fit.w as f32 / 640.0;
        let origin = screen.x(at.x) as f32 - if center { count * step / 2.0 } else { 0.0 };
        let height = round(f64::from(h * screen.fit.h) / 480.0 * 1.2);
        let y = screen.y(at.y) - height / 2;
        for (i, c) in name.iter().enumerate() {
            let Some(cell) = letters::ALPHABET.iter().position(|v| v == c) else {
                continue;
            };
            let source = box_at(
                cell as i32 % 10 * self.cell,
                cell as i32 / 10 * self.cell,
                self.cell,
                self.cell,
            );
            let x = round(f64::from(origin + i as f32 * step));
            let dest = box_at(x, y, round(f64::from(step)), height);
            screen.canvas.image(self.texture, Some(source), dest);
        }
    }
}
