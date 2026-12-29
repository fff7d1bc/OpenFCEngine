use super::*;

impl<C: Canvas> Paint<'_, C> {
    fn symbol(&mut self, row: i32, x: i32, y: i32, ink: u32) {
        match row {
            0 => {
                self.rect(x - 25, y - 19, 50, 33, ink);
                self.rect(x - 21, y - 15, 42, 25, INK);
                self.rect(x - 4, y + 14, 8, 4, ink);
                self.rect(x - 15, y + 18, 30, 4, ink)
            }
            1 => {
                self.rounded(x, y - 3, 54, 30, 9, ink);
                for dx in [-20, 20] {
                    self.rounded(x + dx, y + 9, 14, 18, 5, ink)
                }
                self.rect(x - 20, y - 5, 16, 5, INK);
                self.rect(x - 15, y - 11, 5, 17, INK);
                self.disk(x + 10, y - 1, 4, INK);
                self.disk(x + 18, y - 8, 4, INK)
            }
            2 => {
                self.rect(x - 23, y - 8, 14, 16, ink);
                for i in 0..6 {
                    self.rect(x - 9 + i * 2, y - 9 - i * 2, 2, 18 + i * 4, ink)
                }
                for i in 0..2 {
                    let (w, h) = (i * 8 + 9, i * 6 + 5);
                    self.rect(x + w, y - h, 4, h * 2, ink);
                    self.rect(x + w - 3, y - h - 4, 4, 5, ink);
                    self.rect(x + w - 3, y + h - 1, 4, 5, ink)
                }
            }
            3 => {
                self.disk(x, y, 21, ink);
                self.disk(x, y, 17, INK);
                self.disk(x, y, 10, ink)
            }
            4 => {
                self.rounded(x, y + 3, 54, 34, 6, ink);
                self.rounded(x, y - 14, 24, 12, 4, ink);
                self.disk(x, y + 2, 14, INK);
                self.disk(x, y + 2, 9, ink);
                self.disk(x, y + 2, 5, INK);
                self.rect(x + 17, y - 8, 6, 5, INK)
            }
            _ => {}
        }
    }
    pub(super) fn preferences(&mut self, f: &Frame<'_>, status: &[u8]) {
        let d = f.dialog;
        self.frame(d, 2, false);
        for row in 0..d.rows {
            let disabled = !d.enabled(row);
            let focus = f.cursor.focus == row;
            let b = d.rect(row);
            self.button(b, if row < 5 { b"" } else { d.label(row) }, focus, disabled);
            if row >= 5 {
                continue;
            }
            let (x, y) = (2 * b.x, 2 * b.y + b.h);
            let (ink, accent) = ink(focus, disabled);
            self.symbol(row, x + 62, y, accent);
            self.rect(
                x + 124,
                y - 27,
                2,
                54,
                if disabled {
                    0xff263759
                } else if focus {
                    LIT
                } else {
                    LINE
                },
            );
            let name = d.label(row);
            let detail = d.value(row).unwrap_or_default();
            self.text(
                x + 154 + (name.len() as i32 * 20 - 3) / 2,
                y - 15,
                name,
                (3, 20, 20),
                ink,
            );
            let step = if detail.len() > 55 { 12 } else { 14 };
            self.text(
                x + 154 + (detail.len() as i32 * step - 2) / 2,
                y + 16,
                detail,
                (2, step, 63),
                accent,
            );
            if !disabled {
                self.text(x + 2 * b.w - 40, y, b">", (4, 24, 1), accent)
            }
        }
        self.rect(96, 702, 1088, 2, LINE);
        let warning = status.strip_prefix(&[1]);
        self.caption(
            640,
            741,
            1076,
            warning.unwrap_or(status),
            3,
            if warning.is_some() { GOLD } else { ICE },
        );
        self.caption(
            640,
            886,
            1076,
            if f.connected {
                b"D-PAD   MOVE      A   SELECT      B   BACK"
            } else {
                b"ARROWS   MOVE      ENTER   SELECT      ESC   BACK"
            },
            2,
            BLUE,
        );
    }

    pub(super) fn audio(&mut self, f: &Frame<'_>, steps: &[i32; 3]) {
        let d = f.dialog;
        self.frame(d, 2, false);
        for (index, &saved) in steps.iter().enumerate() {
            let i = index as i32;
            let b = d.rect(i);
            let focus = f.cursor.focus == i;
            let y = 2 * b.y + b.h;
            let dragging = f.cursor.changes.dragging == i;
            let step = if dragging {
                f.cursor.changes.level
            } else {
                saved
            };
            let (ink, accent) = ink(focus, false);
            self.button(b, b"", focus, false);
            self.caption(238, y, 170, d.label(i), 3, ink);
            self.caption((SLIDER_LEFT - 17) * 2, y, 36, b"-", 4, accent);
            self.caption((SLIDER_RIGHT + 17) * 2, y, 36, b"+", 4, accent);
            for j in 0..STEPS {
                let delta = 2 * (SLIDER_RIGHT - SLIDER_LEFT) / STEPS;
                let h = if j % 5 == 4 { 38 } else { 30 };
                self.rect(
                    SLIDER_LEFT * 2 + j * delta + 2,
                    y - h / 2,
                    delta - 4,
                    h,
                    if j < step {
                        accent
                    } else if focus {
                        LIT
                    } else {
                        LINE
                    },
                )
            }
            let draft = Text::<16>::new(format_args!("{}%", step * if i == 2 { 10 } else { 5 }));
            self.caption(
                1042,
                y,
                140,
                if dragging {
                    draft.as_c_str().to_bytes()
                } else {
                    d.value(i).unwrap_or_default()
                },
                3,
                ink,
            )
        }
        self.button(
            d.rect(3),
            join(
                &mut [0; 39],
                &[d.label(3), b"     ", d.value(3).unwrap_or_default()],
            ),
            f.cursor.focus == 3,
            false,
        );
        self.caption(
            640,
            706,
            1064,
            b"PEAK LIMITER REDUCES DISTORTION IN LOUD FIGHTS.",
            2,
            WATER,
        );
        self.button(d.rect(4), d.label(4), f.cursor.focus == 4, false);
        self.caption(
            640,
            886,
            1078,
            if f.connected {
                b"UP / DOWN   SELECT     LEFT / RIGHT   ADJUST     B   BACK"
            } else {
                b"CLICK A BAR OR USE LEFT / RIGHT TO ADJUST     ESC   BACK"
            },
            2,
            BLUE,
        );
    }
    pub(super) fn camera(&mut self, f: &Frame<'_>, cycle: u32) {
        let d = f.dialog;
        self.frame(d, 2, false);
        self.caption(346, 183, 516, b"PLAYER OPTIONS", 3, WATER);
        self.caption(908, 183, 568, b"CAMERA CYCLE", 3, WATER);
        let mut total = 0;
        for row in 0..d.rows {
            let b = d.rect(row);
            let focus = f.cursor.focus == row;
            let (x, y) = (2 * b.x, 2 * b.y + b.h);
            let (ink, accent) = ink(focus, false);
            let name = d.label(row);
            self.button(b, if row < CAMERA_RESET { b"" } else { name }, focus, false);
            if row >= CAMERA_RESET {
                continue;
            }
            if row >= CAMERA_CYCLE {
                let checked = cycle & (1 << (row - CAMERA_CYCLE)) != 0;
                self.rounded(
                    x + 36,
                    y,
                    40,
                    36,
                    6,
                    if focus || checked { accent } else { LINE },
                );
                self.rounded(x + 36, y, 36, 32, 4, INK);
                if checked {
                    self.check(x + 21, y + 1);
                    total += 1
                }
                self.text(
                    x + 74 + (name.len() as i32 * 18 - 3) / 2,
                    y,
                    name,
                    (3, 18, 25),
                    ink,
                )
            } else if row == 1 {
                self.caption(x + b.w, y - 19, 464, name, 2, ink);
                self.caption(
                    x + b.w,
                    y + 15,
                    478,
                    d.value(row).unwrap_or_default(),
                    3,
                    accent,
                );
                self.triangle(x + b.w + 112, y - 22, accent)
            } else {
                let value = d.value(row).unwrap_or_default();
                self.text(
                    x + 20 + (name.len() as i32 * 18 - 3) / 2,
                    y,
                    name,
                    (3, 18, 21),
                    ink,
                );
                self.text(
                    x + 2 * b.w - 20 - (value.len() as i32 * 18 - 3) / 2,
                    y,
                    value,
                    (3, 18, 8),
                    accent,
                )
            }
        }
        let count = Text::<32>::new(format_args!(
            "CAMERA BUTTON    {total} / {}",
            CAMERA_RESET - CAMERA_CYCLE
        ));
        self.symbol(4, 143, 553, WATER);
        self.caption(388, 553, 412, count.as_c_str().to_bytes(), 3, ICE);
        for i in 0..CAMERA_RESET - CAMERA_CYCLE {
            self.rect(
                111 + i * 68,
                594,
                62,
                12,
                if cycle & (1 << i) != 0 { GOLD } else { LINE },
            )
        }
        self.caption(
            346,
            647,
            506,
            if total == 1 {
                b"SWITCH TO THE CHECKED VIEW."
            } else {
                b"CYCLE THROUGH THE CHECKED VIEWS."
            },
            2,
            BLUE,
        );
        let crowd_only = cycle & 31 == 0;
        self.caption(
            640,
            722,
            1088,
            if crowd_only {
                b"CROWD CONTROL ONLY WORKS IN CERTAIN AREAS. THE BUTTON USES STANDARD ELSEWHERE."
            } else {
                b"CROWD CONTROL CAMERAS ARE ONLY AVAILABLE IN CERTAIN AREAS."
            },
            2,
            if crowd_only { GOLD } else { BLUE },
        );
        self.rect(96, 758, 1088, 2, LINE);
        self.caption(640, 781, 1088, d.hint(f.cursor.focus), 3, WATER);
        self.caption(
            640,
            890,
            1088,
            b"ARROWS / D-PAD   MOVE     ENTER / A   SELECT     ESC / B   BACK",
            2,
            BLUE,
        )
    }
    pub(super) fn triangle(&mut self, x: i32, y: i32, ink: u32) {
        for i in 0..4 {
            self.rect(x + 2 * i, y + 2 * i, 14 - 4 * i, 2, ink)
        }
    }
    pub(super) fn picture(
        &mut self,
        b: Rect,
        name: &[u8],
        value: Option<&[u8]>,
        focus: bool,
        disabled: bool,
        picker: bool,
    ) {
        self.button(b, if value.is_some() { b"" } else { name }, focus, disabled);
        let Some(value) = value else { return };
        let y = 2 * b.y + b.h;
        let (left, right) = (2 * (b.x + 10), 2 * (b.x + b.w - 20));
        let (ink, accent) = ink(focus, disabled);
        self.text(
            left + (name.len() as i32 * 18 - 3) / 2,
            y,
            name,
            (3, 18, 17),
            ink,
        );
        self.text(
            right - (value.len() as i32 * 18 - 3) / 2,
            y,
            value,
            (3, 18, 13),
            accent,
        );
        if picker {
            self.triangle(2 * (b.x + b.w - 11) - 7, y - 3, accent)
        }
    }
    fn diagram(&mut self, v: &Display<'_>) {
        let w = 100 * v.width / v.height.max(1);
        let left = 195 - w / 2;
        self.rect(left - 3, 593, w + 6, 106, BLUE);
        self.rect(left, 596, w, 100, INK);
        for i in 1..4 {
            self.rect(left + w * i / 4, 598, 2, 96, 0xff123068);
            self.rect(left + 2, 596 + i * 25, w - 4, 2, 0xff123068)
        }
        self.rect(147, 629, 96, 34, INK);
        self.caption(195, 646, 96, v.aspect, 3, WATER);
        let dimensions = Text::<32>::new(format_args!("{}X{}", v.width, v.height));
        self.caption(
            437,
            620,
            256,
            if v.locked {
                b"CURRENT GAME VIEW"
            } else {
                b"GAME VIEW ON SAVE"
            },
            2,
            BLUE,
        );
        self.caption(437, 666, 256, dimensions.as_c_str().to_bytes(), 4, GOLD)
    }
    fn brightness(&mut self, v: &Display<'_>) {
        for row in 0..2 {
            let y = 478 + row * 150;
            self.caption(
                330,
                y,
                478,
                if row == 0 {
                    b"DEFAULT BRIGHTNESS"
                } else {
                    b"YOUR BRIGHTNESS"
                },
                2,
                BLUE,
            );
            for i in 0..16 {
                let gray = crate::render::classic::channel(
                    17 * i,
                    255,
                    if row == 0 { 0 } else { v.brightness },
                );
                self.rect(
                    106 + 28 * i32::from(i),
                    y + 24,
                    28,
                    40,
                    0xff000000 + 0x10101 * u32::from(gray),
                )
            }
        }
    }
    pub(super) fn display(&mut self, f: &Frame<'_>, v: &Display<'_>) {
        let d = f.dialog;
        self.frame(d, 2, false);
        let details = v.descriptions.is_some();
        self.caption(
            330,
            183,
            480,
            if details { b"VISIBILITY" } else { b"SCREEN" },
            3,
            WATER,
        );
        self.caption(
            892,
            183,
            598,
            if details {
                b"HD EFFECTS"
            } else {
                b"HD APPEARANCE"
            },
            3,
            WATER,
        );
        for row in 0..d.rows {
            let b = d.rect(row);
            self.picture(
                b,
                d.label(row),
                d.value(row),
                f.cursor.focus == row,
                !d.enabled(row),
                v.pickers & (1 << row) != 0,
            );
            if let Some(lines) = &v.descriptions {
                self.caption(
                    2 * b.x + b.w,
                    2 * (b.y + b.h) + 16,
                    2 * b.w,
                    lines[row as usize],
                    2,
                    if d.enabled(row) { ICE } else { 0xff65789e },
                )
            }
        }
        if details {
            self.brightness(v)
        } else {
            self.diagram(v)
        }
        self.rect(96, 758, 1088, 2, LINE);
        self.caption(640, 781, 1088, d.hint(f.cursor.focus), 3, WATER);
        self.caption(640, 890, 1088, v.status, 2, GOLD)
    }
}
