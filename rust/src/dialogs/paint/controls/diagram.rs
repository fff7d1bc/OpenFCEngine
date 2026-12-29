use super::*;

impl<C: Canvas> Paint<'_, C> {
    /// Interpolate the silhouette of each grip from (y, outer, inner)
    /// half-widths. The opening below the bridge begins at row 459.
    pub(in super::super) fn shell(&mut self) {
        const SHAPE: [[i32; 3]; 18] = [
            [214, 135, 0],
            [216, 153, 0],
            [221, 171, 0],
            [228, 184, 0],
            [237, 194, 0],
            [251, 203, 0],
            [277, 215, 0],
            [333, 231, 0],
            [394, 243, 0],
            [447, 246, 0],
            [458, 245, 0],
            [459, 245, 84],
            [463, 244, 108],
            [471, 242, 123],
            [485, 237, 137],
            [493, 229, 146],
            [499, 216, 157],
            [502, 201, 170],
        ];
        for pair in SHAPE.windows(2) {
            let (a, b) = (pair[0], pair[1]);
            for y in a[0]..b[0] {
                let at = |i: usize| a[i] + (b[i] - a[i]) * (y - a[0]) / (b[0] - a[0]);
                let (outer, inner) = (at(1), at(2));
                let light = ((490 - y) / 13).max(0) as u32;
                let width = outer - inner;
                for left in [true, false] {
                    let x = 640 + if left { -outer } else { inner };
                    self.rect(x, y, width, 1, 0xff669cd6);
                    if !(217..499).contains(&y) {
                        continue;
                    }
                    let edge = if inner == 0 { 0 } else { 4 };
                    self.rect(
                        x + if left { 4 } else { edge },
                        y,
                        width - 4 - edge,
                        1,
                        0xff11284d,
                    );
                    let edge = if inner == 0 { 0 } else { 9 };
                    if (223..493).contains(&y) && width > 21 {
                        self.rect(
                            x + if left { 11 } else { edge },
                            y,
                            width - 11 - edge,
                            1,
                            0xff0a1934 + light * 0x010204,
                        )
                    }
                }
            }
        }
        for i in 0..5 {
            for side in [-1, 1] {
                let x = 640 + side * (203 - i * 3);
                self.rounded(x, 408 + i * 13, 44, 6, 3, 0xff061128);
                self.rounded(x, 410 + i * 13, 38, 2, 1, 0xff27467a)
            }
        }
        self.rect(557, 455, 166, 2, 0xff11284d);
        self.rect(551, 457, 178, 3, 0xff669cd6)
    }
    fn thumb(&mut self, x: i32, y: i32, dx: i32, dy: i32, lit: bool, letter: &[u8]) {
        self.disk(x, y, 51, 0xff365988);
        self.disk(x, y, 48, INK);
        let (x, y) = (x + dx * 11 / 100, y + dy * 11 / 100);
        self.disk(x, y, 36, if lit { GOLD } else { 0xff6598c9 });
        self.disk(x, y + 1, 33, if lit { LIT } else { 0xff132648 });
        self.disk(x, y, 26, if lit { 0xff92480b } else { 0xff243f69 });
        self.disk(x, y, 23, if lit { LIT } else { 0xff0b1c39 });
        self.caption(x, y, 32, letter, 3, if lit { CREAM } else { ICE })
    }
    fn dpad(&mut self, x: i32, y: i32, bits: u32) {
        self.disk(x, y, 52, 0xff0a1834);
        for (width, length, ink) in [(37, 97, 0xff517faf), (31, 91, INK), (24, 85, 0xff223f6c)] {
            self.rounded(x, y, width, length, 6, ink);
            self.rounded(x, y, length, width, 6, ink)
        }
        let arrows: [(i32, i32, u32); 4] = [
            (0, -1, button::UP),
            (0, 1, button::DOWN),
            (-1, 0, button::LEFT),
            (1, 0, button::RIGHT),
        ];
        for (dx, dy, button) in arrows {
            let on = bits & button != 0;
            if on {
                self.rounded(x + dx * 30, y + dy * 30, 26, 26, 3, GOLD)
            }
            for j in 0..8 {
                let t = 34 - j;
                self.rect(
                    x + dx * t - dy.abs() * j,
                    y + dy * t - dx.abs() * j,
                    1 + 2 * dy.abs() * j,
                    1 + 2 * dx.abs() * j,
                    if on { INK } else { BLUE },
                )
            }
        }
    }
    pub(super) fn cap(
        &mut self,
        x: i32,
        y: i32,
        name: &[u8],
        lit: bool,
        color: u32,
        (w, h): (i32, i32),
    ) {
        let r = w.min(h) / 3;
        self.rounded(x, y, w, h, r, if lit { GOLD } else { color });
        self.rounded(x, y, w - 4, h - 4, r - 2, if lit { LIT } else { INK });
        self.caption(
            x,
            y,
            w - 10,
            name,
            if h > 42 { 3 } else { 2 },
            if lit { CREAM } else { color },
        )
    }
    pub(crate) fn callout(
        &mut self,
        left: bool,
        i: usize,
        cap: &[u8],
        action: &[u8],
        on: bool,
        color: u32,
    ) {
        let y = [180, 232, 296, 350, 410, 464, 525][i];
        let width = if cap.len() > 2 { 84 } else { 60 };
        self.cap(
            if left { 125 } else { 1155 },
            y,
            cap,
            on,
            color,
            (width, 38),
        );
        let n = action.len() as i32;
        if n == 0 {
            return;
        }
        let step = 18.min(208 / n);
        let half = (n * step - 3) / 2;
        self.text(
            if left { 183 + half } else { 1097 - half },
            y,
            action,
            (3, step, 13),
            if on { GOLD } else { ICE },
        )
    }
    pub(crate) fn gamepad(&mut self, v: &Controls<'_>, preset: i32) {
        let bindings = if v.page == Control::Preset && matches!(preset, 0 | 1) {
            Pad::PRESETS[preset as usize].binding
        } else {
            v.bindings
        };
        let p = if v.page == Control::Test {
            v.info
        } else {
            Device::default()
        };
        let held = |slot: usize| p.held & (1u32 << slot) != 0;
        const LEGACY: [&[u8]; 10] = [
            b"A", b"SPACE", b"Z", b"TAB", b"Q", b"W", b"UNUSED", b"Z", b"E", b"UNUSED",
        ];
        let name = |slot: usize| {
            if v.direct {
                action_name(bindings[slot])
            } else {
                LEGACY[slot]
            }
        };
        for side in 0..2 {
            let left = side == 0;
            let x = if left { 498 } else { 782 };
            let t = 6 + side;
            let b = 4 + side;
            let trigger = if left { b"LT" } else { b"RT" };
            let bumper = if left { b"LB" } else { b"RB" };
            self.callout(left, 0, trigger, name(t), held(t), BLUE);
            self.callout(left, 1, bumper, name(b), held(b), BLUE);
            self.cap(x, 174, trigger, held(t), BLUE, (84, 42));
            self.cap(x, 216, bumper, held(b), WATER, (124, 36))
        }
        let [lx, ly, rx, ry, ..] = p.percent;
        self.thumb(
            492,
            307,
            lx,
            ly,
            p.buttons & button::L3 != 0 || p.stick != 0,
            b"L",
        );
        self.thumb(
            707,
            401,
            rx,
            ry,
            p.buttons & button::R3 != 0 || p.right_stick != 0,
            b"R",
        );
        self.dpad(565, 400, p.buttons);
        self.cap(585, 299, b"BACK", held(8), BLUE, (68, 31));
        self.cap(672, 299, b"START", p.start, BLUE, (78, 31));
        for k in 0..3 {
            self.rect(625 + k * 12, 351, 7, 9 + 4 * k, 0xff3f97ed)
        }
        let face = [
            (786, 350, b"A", 0xff63ec98),
            (830, 306, b"B", 0xffff8172),
            (742, 306, b"X", 0xff69b7ff),
            (786, 262, b"Y", 0xffffd463),
        ];
        for (i, (x, y, letter, color)) in face.into_iter().enumerate() {
            let on = held(i);
            self.disk(x, y, 24, 0xff06112b);
            self.disk(x, y, 21, if on { GOLD } else { color });
            self.disk(x, y, 18, if on { LIT } else { INK });
            self.caption(x, y, 30, letter, 3, if on { CREAM } else { color });
            self.callout(false, 5 - i, letter, name(i), on, color)
        }
        let moving = if v.direct {
            in_use(v.left, p.stick)
        } else {
            p.stick != 0
        };
        self.callout(
            true,
            2,
            b"L",
            if v.direct {
                stick_name(v.left)
            } else {
                b"ARROW KEYS"
            },
            moving,
            WATER,
        );
        self.callout(
            true,
            3,
            b"D-PAD",
            if v.direct {
                b"MOVE / TURN"
            } else {
                b"ARROW KEYS"
            },
            p.buttons & button::DPAD != 0,
            WATER,
        );
        self.callout(true, 4, b"BACK", name(8), held(8), BLUE);
        self.callout(true, 5, b"START", b"PAUSE", p.start, BLUE);
        for i in [10, 11] {
            if v.direct && bindings[i] != u8::MAX {
                self.callout(
                    i == 10,
                    6,
                    if i == 10 { b"L3" } else { b"R3" },
                    name(i),
                    held(i),
                    BLUE,
                )
            }
        }
        let old = v.direct && bindings[TILT] != u8::MAX;
        let mut buffer = [0; 53];
        let tilt = if old {
            join(&mut buffer, &[b"R STICK LEFT / RIGHT    ", name(TILT)])
        } else {
            join(
                &mut buffer,
                &[
                    b"R STICK    ",
                    if v.direct {
                        stick_name(v.right)
                    } else {
                        b"OFF"
                    },
                ],
            )
        };
        let active = if old {
            held(TILT)
        } else {
            v.direct && in_use(v.right, p.right_stick)
        };
        self.caption(640, 525, 472, tilt, 2, if active { GOLD } else { WATER })
    }
}
