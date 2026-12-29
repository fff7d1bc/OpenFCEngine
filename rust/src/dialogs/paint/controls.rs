use super::*;
use crate::{
    dialogs::controls::{KEY_ROWS, action_name, footer, in_use, stick_help, stick_name},
    input::controller::{button, layout::TILT},
    profile::settings::Pad,
};
mod diagram;

impl<C: Canvas> Paint<'_, C> {
    fn keys(&mut self, guide: &Keys<'_>, report_f9: bool) {
        let shortcut = if report_f9 {
            b"ESC   PAUSE             F9   SAVE A FRAME REPORT"
        } else {
            b"ESC   PAUSE             F8   SAVE A FRAME REPORT"
        };
        if guide.players == 2 {
            self.caption(277, 171, 316, b"PLAYER ONE", 3, WATER);
            self.caption(640, 171, 316, b"ACTION", 3, BLUE);
            self.caption(1003, 171, 316, b"PLAYER TWO", 3, WATER);
            self.rect(96, 428, 1088, 2, LINE);
            for (row, &(index, action)) in KEY_ROWS.iter().enumerate() {
                let y = 204 + 34 * row as i32 + if row >= 7 { 8 } else { 0 };
                self.caption(640, y, 310, action, 3, ICE);
                for (p, x) in [277, 1003].into_iter().enumerate() {
                    let shared = guide.shared[p] & (1 << index) != 0;
                    self.rounded(x, y, 300, 30, 9, if shared { GOLD } else { LINE });
                    self.rounded(x, y, 296, 26, 7, if shared { LIT } else { INK });
                    self.caption(
                        x,
                        y,
                        282,
                        guide.names[p][index],
                        3,
                        if shared { CREAM } else { WATER },
                    )
                }
            }
            let shared = guide.shared[0] != 0;
            self.caption(
                640,
                699,
                1060,
                if shared {
                    b"GOLD KEYS CONTROL BOTH PLAYERS"
                } else {
                    b"NO SHARED KEYS"
                },
                3,
                if shared { GOLD } else { BLUE },
            );
            self.caption(640, 747, 1060, shortcut, 2, BLUE);
            return;
        }
        for (col, x) in [98, 658].into_iter().enumerate() {
            self.caption(
                x + 130,
                173,
                252,
                if col == 0 { b"MOVEMENT" } else { b"ACTIONS" },
                3,
                WATER,
            );
            for i in 0..7 {
                let y = 229 + 57 * i as i32;
                let (index, action) = KEY_ROWS[i + 7 * col];
                self.rect(x, y - 29, 523, 2, 0xff123668);
                self.caption(x + 130, y, 258, action, 3, ICE);
                self.cap(x + 397, y, guide.names[0][index], false, WATER, (235, 44))
            }
        }
        self.caption(640, 674, 1050, shortcut, 3, GOLD);
        self.caption(
            640,
            734,
            1060,
            b"MENUS     ARROWS OR TAB TO MOVE     ENTER TO SELECT     ESC TO GO BACK",
            2,
            BLUE,
        )
    }
    fn meters(&mut self, v: &Controls<'_>) {
        let info = &v.info;
        let [lx, ly, rx, ry, lt, rt] = info.percent;
        self.caption(640, 592, 1100, info.input, 3, GOLD);
        let sticks = Text::<96>::new(format_args!(
            "LEFT STICK   {lx:4}%  {ly:4}%      RIGHT STICK   {rx:4}%  {ry:4}%"
        ));
        self.caption(640, 645, 1100, sticks.as_c_str().to_bytes(), 3, ICE);
        let zone = if v.direct { v.deadzone } else { 25 };
        let triggers = Text::<96>::new(format_args!(
            "LT   {lt:3}%        RT   {rt:3}%        DEAD ZONE   {zone}%"
        ));
        self.caption(640, 691, 1100, triggers.as_c_str().to_bytes(), 3, ICE);
        self.caption(
            640,
            750,
            1060,
            if !info.connected {
                b"CONNECT A GAMEPAD OR USE A STEAM GAMEPAD LAYOUT."
            } else if v.follow_auto && info.count > 1 {
                b"AUTO   PRESS A D-PAD DIRECTION ON THE PAD YOU WANT TO TEST."
            } else {
                b"PRESS A BUTTON TO LIGHT UP ITS ACTION."
            },
            2,
            BLUE,
        )
    }
    pub(super) fn controls(&mut self, f: &Frame<'_>, v: &Controls<'_>) {
        let d = f.dialog;
        let pad = !matches!(v.page, Control::Keyboard | Control::Remap);
        self.frame(d, 2, pad);
        if v.page == Control::Keyboard {
            self.keys(&v.keys, v.report_f9)
        } else if pad {
            self.gamepad(v, f.cursor.focus);
            self.rect(96, 552, 1088, 2, LINE)
        }
        match v.page {
            Control::Preset if v.bindings[TILT] != u8::MAX => self.caption(
                640,
                829,
                1080,
                b"BOTH PRESETS REMOVE YOUR OLD RIGHT STICK TILT BINDING.",
                2,
                GOLD,
            ),
            Control::Preset => self.caption(
                640,
                829,
                1080,
                b"BUTTON PRESETS KEEP YOUR STICK MOVEMENT AND DEAD ZONE.",
                2,
                ICE,
            ),
            Control::Sticks => {
                self.caption(640, 750, 1080, stick_help(v, f.cursor.focus), 3, WATER)
            }
            Control::Test => self.meters(v),
            Control::Pause => {
                let mut report = [0; 63];
                let text = join(
                    &mut report,
                    &[
                        if v.report_f9 { b"F9" } else { b"F8" },
                        if v.report_shortcut {
                            b" OR BOTH STICKS"
                        } else {
                            b""
                        },
                        b"   SAVE A FRAME REPORT",
                    ],
                );
                self.caption(640, 592, 1080, text, 2, BLUE);
                self.caption(
                    640,
                    628,
                    1100,
                    b"CHANGE BUTTONS AND STICKS IN PREFERENCES FROM THE MAIN MENU.",
                    2,
                    ICE,
                )
            }
            _ => {}
        }
        for i in 0..d.rows {
            let b = d.rect(i);
            let stick = v.page == Control::Sticks && i < 2;
            let focus = i == f.cursor.focus;
            self.button(
                b,
                if stick { b"" } else { d.label(i) },
                focus,
                !d.enabled(i),
            );
            if stick {
                let y = 2 * b.y + b.h;
                let (ink, arrow) = ink(focus, false);
                self.caption(2 * b.x + 46, y, 36, b"<", 3, arrow);
                self.caption(
                    460,
                    y,
                    267,
                    if i == 0 {
                        b"LEFT STICK"
                    } else {
                        b"RIGHT STICK"
                    },
                    3,
                    ink,
                );
                self.caption(793, y, 277, d.label(i), 3, ink);
                self.caption(2 * (b.x + b.w) - 46, y, 36, b">", 3, arrow)
            }
        }
        self.caption(640, 892, 1078, footer(v), 2, BLUE)
    }
}
