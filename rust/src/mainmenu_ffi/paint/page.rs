//! Draw setup controls in PC units, leaving the live rotating previews
//! and the original software frame untouched.
use super::{draw::Font, *};
use crate::mainmenu::Catalogue;

struct Page<'a> {
    screen: &'a Screen<'a>,
    layout: &'a Layout,
    font: Font<'a>,
}

impl Screen<'_> {
    pub(super) fn paint(
        &self,
        r: Records<'_>,
        layout: &Layout,
        images: &mut Images,
        backdrop: bool,
        maps: Catalogue,
    ) -> bool {
        let updated = self.font(images);
        if updated && let Some(texture) = images.font.as_ref() {
            self.extend();
            if !backdrop {
                self.grips()
            }
            let page = Page {
                screen: self,
                layout,
                font: Font {
                    texture,
                    cell: images.cell,
                },
            };
            page.setup(r);
            if layout.custom {
                page.catalogue(maps, &mut images.rows)
            }
        }
        let Some(id) = self.focus else { return updated };
        let hit = layout.buttons[id].hit;
        let custom = layout.custom && updated && (id == REFRESH || id >= ROW);
        if (MAP_FIRST..EQUIPMENT).contains(&id) {
            if !self.district(r, layout, id, images) {
                self.outline(hit)
            }
        } else if !custom {
            if matches!(id, LEVEL_DOWN | LEVEL_UP) {
                let p = layout.buttons[id].center;
                self.outline(Rect {
                    x: p.x - 11,
                    y: p.y - 10,
                    width: 22,
                    height: 20,
                });
            } else if !updated || id >= MOVIE {
                self.outline(hit);
            }
        }
        updated
    }
}

impl Page<'_> {
    fn text(&self, area: (i32, i32, i32, i32), center: bool, name: &[u8], color: u32) {
        let (x, y, w, h) = area;
        self.font
            .label(self.screen, Point { x, y }, (w, h), center, name, color);
    }

    fn caption(
        &self,
        area: (i32, i32, i32, i32),
        center: bool,
        args: core::fmt::Arguments<'_>,
        color: u32,
    ) {
        let mut line = [0; 52];
        if Text(&mut line).write_fmt(args).is_ok()
            && let Ok(label) = CStr::from_bytes_until_nul(&line)
        {
            self.text(area, center, label.to_bytes(), color);
        }
    }

    fn pill(&self, id: usize, label: &[u8], w: i32) {
        let target = self.layout.buttons[id];
        if !target.visible {
            return;
        }
        let selected = self.screen.focus == Some(id);
        let muted = !selected && (!target.enabled || id == NETWORK);
        let Point { x, y } = target.center;
        self.screen
            .band(self.screen.area(x - w / 2, y - 9, w, 18), selected, muted);
        self.text(
            (x, y, w - 17, 9),
            true,
            label,
            if muted {
                MUTED
            } else if selected {
                AMBER
            } else {
                WHITE
            },
        );
    }

    fn arrow(&self, id: usize, width: i32, height: i32, label: &[u8]) {
        let Point { x, y } = self.layout.buttons[id].center;
        let color = if self.screen.focus == Some(id) {
            GOLD
        } else if self.layout.available(id) {
            BLUE
        } else {
            MUTED
        };
        self.text((x, y, width, height), true, label, color);
    }

    fn setup(&self, r: Records<'_>) {
        let buttons: [&[u8]; 14] = [
            b"START",
            b"MAP",
            b"MODE",
            b"NEW GAME",
            b"LOAD GAME",
            b"SAVE GAME",
            b"PREFERENCES",
            b"HELP",
            b"QUIT",
            b"",
            b"",
            b"BRIEFING",
            b"REPLAYS",
            b"NETWORK",
        ];
        for (id, name) in buttons.iter().enumerate() {
            if !name.is_empty() {
                self.pill(
                    id,
                    name,
                    match id {
                        START | BRIEFING => 118,
                        MAP | MODE => 68,
                        _ => 168,
                    },
                )
            }
        }
        let s = self.screen;
        let l = self.layout;
        s.fill(286, 40, 164, 14, DARK);
        s.fill(286, 70, 164, 14, DARK);
        self.text(
            (291, 47, 157, 9),
            false,
            if l.custom {
                b"CUSTOM"
            } else if l.campaign {
                b"CRIME WAR"
            } else {
                b"PRECINCT ASSAULT"
            },
            WHITE,
        );
        self.text(
            (291, 77, 157, 9),
            false,
            if l.two { b"2 PLAYER" } else { b"1 PLAYER" },
            WHITE,
        );
        let sidebar = if l.campaign { 0x488228 } else { 0x488200 };
        if r.u8(sidebar + 20 + 16) & 4 == 0 {
            s.fill(305, 255, 86, 11, 0x000418);
            self.text((307, 260, 83, 7), false, b"COMPLETED", BLUE);
        }
        s.fill(300, 268, 221, 16, 0x000418);
        let name = district::label(l.campaign, l.map);
        if l.sky {
            self.caption(
                (305, 276, 214, 9),
                false,
                format_args!(
                    "{}  /  LEVEL {}",
                    name.to_str().unwrap_or_default(),
                    l.level
                ),
                0x49c7ff,
            );
        } else {
            self.text((305, 276, 214, 9), false, name.to_bytes(), 0x49c7ff);
        }
        self.equipment(r, 0);
        if l.two {
            self.equipment(r, 1)
        }
        if !l.sky {
            return;
        }
        s.fill(327, 327, 307, 18, DARK);
        self.text((333, 336, 122, 9), false, b"SKY CAPTAIN", WHITE);
        if l.maximum > 1 {
            self.caption(
                (470, 336, 151, 8),
                false,
                format_args!("LEVELS 1 - {}", l.maximum),
                BLUE,
            );
        } else {
            self.text((470, 336, 151, 8), false, b"LEVEL 1 ONLY", BLUE);
        }
        s.fill(324, 452, 111, 24, DARK);
        self.caption(
            (379, 464, 56, 9),
            true,
            format_args!("LEVEL {}", l.level),
            GOLD,
        );
        self.arrow(LEVEL_DOWN, 14, 11, b"<");
        self.arrow(LEVEL_UP, 14, 11, b">");
    }

    fn equipment(&self, r: Records<'_>, player: u32) {
        let shift = 326 * player as i32;
        let screen = self.screen;
        if let Some(name) = layout::caption(r, player, 6) {
            screen.fill(18 + shift, 456, 65, 16, DARK);
            self.text((50 + shift, 464, 61, 9), true, name.to_bytes(), WHITE);
        }
        let x = 176 + shift;
        for row in 0..3 {
            let Some(name) = layout::caption(r, player, row) else {
                continue;
            };
            let y = 331 + row as i32 * 49;
            screen.fill(x, y, 136, 12, DARK);
            screen.fill(x, y + 12, 76, 26, DARK);
            self.text((x + 1, y + 6, 133, 8), false, name.to_bytes(), WHITE);
            self.text((x + 1, y + 18, 69, 7), false, b"FIRING RATE", BLUE);
            self.text((x + 1, y + 30, 69, 7), false, b"DAMAGE", BLUE);
        }
    }

    fn catalogue(&self, maps: Catalogue, rows: &mut [Row; PAGE]) {
        let screen = self.screen;
        let status = host::status();
        screen.fill(296, 95, 232, 192, 0x1097ef);
        screen.fill(298, 97, 228, 188, 0x01071a);
        if maps.count == 0 {
            self.text(
                (412, 150, 208, 9),
                true,
                status.unwrap_or(c"NO CUSTOM MISSIONS YET.").to_bytes(),
                BLUE,
            );
            self.text((412, 186, 194, 8), true, b"ADD PC PA MAPS TO", WHITE);
            self.text((412, 204, 213, 9), true, b"MODS/CUSTOM_MISSIONS", GOLD);
            self.text((412, 231, 200, 8), true, b"THEN CHOOSE REFRESH", WHITE);
        }
        for (i, cached) in rows.iter_mut().enumerate() {
            let index = screen.first + i;
            if index >= maps.count {
                break;
            }
            let target = self.layout.buttons[ROW + i];
            let x = target.hit.x + 12;
            let y = target.center.y;
            let width = target.hit.width - 24;
            let picked = Some(index) == maps.selected;
            let hot = screen.focus == Some(ROW + i);
            if hot {
                screen.band(
                    screen.area(target.hit.x, y - 10, target.hit.width, 20),
                    picked,
                    false,
                );
            }
            let Some((bytes, path)) = host::row(index) else {
                continue;
            };
            let name = CStr::from_bytes_until_nul(&bytes)
                .unwrap_or_default()
                .to_bytes();
            let color = match (picked, hot) {
                (true, true) => AMBER,
                (true, false) => GOLD,
                (false, true) => WHITE,
                (false, false) => BLUE,
            };
            if name.contains(&b'?')
                && cached.show(
                    screen.canvas,
                    index,
                    path,
                    screen.area(x, y - 8, width, 16),
                    color,
                )
            {
                continue;
            }
            if name.len() > 28 {
                let mut short = [0; 28];
                let (top, bottom) = letters::wrap(name, &mut short);
                self.text((x, y - 5, width, 7), false, top, color);
                self.text((x, y + 4, width, 7), false, bottom, color);
            } else {
                self.text((x, y, width, 9), false, name, color);
            }
        }
        if maps.count > PAGE || (maps.count != 0 && status.is_some()) {
            screen.fill(302, 251, 220, 1, 0x1058aa);
        }
        if maps.count > PAGE {
            self.arrow(PREV, 18, 11, b"<");
            self.arrow(NEXT, 18, 11, b">");
            self.caption(
                (412, 270, 142, 8),
                true,
                format_args!(
                    "PAGE {} / {}",
                    screen.first / PAGE + 1,
                    maps.count.div_ceil(PAGE)
                ),
                WHITE,
            );
        } else if maps.count != 0
            && let Some(status) = status
        {
            self.text((412, 270, 201, 8), true, status.to_bytes(), BLUE);
        }
        self.pill(REFRESH, b"REFRESH", 118);
    }
}

impl Row {
    fn show(
        &mut self,
        canvas: &Canvas,
        index: usize,
        name: [u32; 260],
        area: FRect,
        color: u32,
    ) -> bool {
        let (w, h) = (area.w as i32, area.h as i32);
        if self.name != name || self.w != w || self.h != h {
            canvas.discard(&mut self.texture);
            self.name = name;
            self.w = w;
            self.h = h;
            self.texture = canvas.upload(w, h, Filter::Default, |pixels, pitch| {
                pitch == w as usize && host::mask(index, w, h, pixels)
            });
        }
        let Some(texture) = self.texture.as_ref() else {
            return false;
        };
        canvas.tint(texture, color);
        canvas.image(texture, None, area)
    }
}
