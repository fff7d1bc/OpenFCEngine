use super::*;

impl Lobby<'_> {
    // Both pilots see the same short ID even when their local filenames
    // differ or one pilot has no matching file. Reserve a line for it.
    #[cfg_attr(feature = "module-tests", allow(dead_code))]
    pub(crate) fn custom_map(name: Option<&str>, id: &str) -> Text<56> {
        let label = name.unwrap_or("MAP MISSING");
        if label.len() > 31 && label.is_ascii() {
            // Version numbers often come last.
            let tail = &label[label.len() - 8..];
            Text::new(format_args!("{label:.20}...{tail}\nCUSTOM ID  {id}"))
        } else {
            Text::new(format_args!("{label}\nCUSTOM ID  {id}"))
        }
    }
}

impl<C: Canvas> Paint<'_, C> {
    pub(super) fn results(&mut self, f: &Frame<'_>) {
        let d = f.dialog;
        // Keep the statistics visible, replacing only the old button prompt.
        self.rect(0, 822, 1280, 138, INK);
        self.rect(0, 822, 1280, 2, LINE);
        for row in 0..d.rows {
            let b = d.rect(row);
            self.button(b, d.label(row), f.cursor.focus == row, !d.enabled(row));
            self.caption(2 * b.x + b.w, 930, 2 * b.w - 8, d.hint(row), 3, WATER);
        }
        self.caption(640, 930, 1216, d.body, 3, WATER);
    }

    pub(super) fn network(&mut self, f: &Frame<'_>, address: Option<&[u8]>) {
        let d = f.dialog;
        self.frame(d, 3, false);
        if let Some(ip) = address {
            self.rect(244, 215, 792, 124, LINE);
            self.rect(247, 218, 786, 118, INK);
            self.caption(640, 277, 756, address_field(&mut [0; 63], ip), 5, GOLD);
            self.caption(640, 390, 1080, d.value(0).unwrap_or_default(), 3, WATER);
        }
        for row in 0..d.rows {
            let b = d.rect(row);
            let focus = f.cursor.focus == row;
            if address.is_some() || row == 2 {
                self.button(b, d.label(row), focus, false);
                continue;
            }
            self.button(b, b"", focus, false);
            let (ink, accent) = ink(focus, false);
            let y = 2 * b.y + b.h;
            self.monitor(204, y, accent);
            self.rect(274, y - 40, 2, 80, if focus { LIT } else { LINE });
            let note: &[u8] = if row == 0 {
                b"CHOOSE A MAP AND SHARE YOUR IP"
            } else {
                b"ENTER THE HOST'S NAME OR IP"
            };
            self.0.letters((316, y - 36), d.label(row), 4, 25, ink);
            self.0.letters((316, y + 12), note, 3, 18, accent);
            self.text(1098, y, b">", (4, 24, 1), accent)
        }
        self.caption(
            640,
            864,
            1082,
            if f.connected {
                b"D-PAD   MOVE      A   SELECT      B   BACK"
            } else {
                b"ARROWS   MOVE      ENTER   SELECT      ESC   BACK"
            },
            2,
            BLUE,
        );
    }

    fn team_badge(&mut self, x: i32, y: i32, color: u32) {
        // Angular helmet and a visor, aligned to whole 480p pixels.
        self.rounded(x, y, 56, 64, 12, color);
        self.rect(x - 34, y - 8, 68, 20, color);
        self.rect(x - 24, y - 16, 48, 28, INK);
        self.rect(x - 18, y - 10, 36, 8, WATER);
        self.rect(x - 16, y + 18, 32, 4, INK);
        self.rect(x - 12, y + 26, 24, 4, INK);
    }

    pub(super) fn lobby(&mut self, f: &Frame<'_>, room: &Lobby<'_>) {
        let d = f.dialog;
        self.frame(d, 3, false);
        if let Some(ping) = room.ping {
            let role: &[u8] = if room.host {
                b"LAN HOST   NORMAL"
            } else {
                b"LAN GUEST   NORMAL"
            };
            self.caption(272, 116, 364, role, 3, ICE);
            let ink = if ping.warning { GOLD } else { WATER };
            self.caption(1008, 116, 364, ping.grade, 3, ink);
        }
        let focus = f.cursor.focus;
        for row in 0..2 {
            let b = d.rect(row);
            let x = 2 * b.x;
            let y = 2 * b.y + b.h;
            let name = d.label(row);
            let value = d.value(row).unwrap_or_default();
            let margin = if row == 0 { 132 } else { 212 };
            let (ink, accent) = ink(focus == row, false);
            if d.enabled(row) {
                self.button(b, b"", focus == row, false);
                self.caption(x + 2 * b.w - 30, y, 32, b">", 3, accent);
            } else {
                self.rect(x, y - b.h, 2 * b.w, 2 * b.h, INK)
            }
            self.caption(x + margin / 2, y, margin - 12, name, 3, accent);
            self.rect(x + margin, y - 26, 2, 52, LINE);
            let center = x + b.w + margin / 2 - 16;
            let width = 2 * b.w - margin - 62;
            let mut lines = value.splitn(2, |&b| b == b'\n');
            let title = lines.next().unwrap_or_default();
            if let Some(id) = lines.next() {
                self.caption(center, y - 14, width, title, 3, ink);
                self.caption(center, y + 14, width, id, 3, accent);
            } else {
                self.caption(center, y, width, title, 3, ink);
            }
        }
        for (seat, color) in [0xffff8580, 0xff70bcff].into_iter().enumerate() {
            let local = seat == room.pilot;
            let awaiting = !room.joined && !local;
            let role: &[u8] = if local {
                b"YOU"
            } else if room.host {
                b"GUEST"
            } else {
                b"HOST"
            };
            let team: &[u8] = if seat == 0 { b"P1 RED" } else { b"P2 BLUE" };
            let x = room.weapon(seat, 0).x * 2;
            self.team_badge(x + 60, 321, color);
            self.0.letters(
                (x + 122, 282),
                join(&mut [0; 20], &[team, b"   ", role]),
                3,
                20,
                color,
            );
            let (state, ink): (&[u8], _) = if awaiting && !room.host {
                (b"CONNECTING", BLUE)
            } else if awaiting {
                (b"OPEN", BLUE)
            } else if room.ready[seat] {
                (b"READY", 0xff92f8ad)
            } else {
                (b"NOT READY", ICE)
            };
            self.0.letters((x + 122, 331), state, 3, 19, ink);
            for (slot, &weapon) in room.weapons[seat].iter().enumerate() {
                let b = room.weapon(seat, slot as i32);
                let row = slot as i32 + 2;
                let y = 2 * b.y + b.h;
                if local {
                    self.caption(640, y, 144, d.label(row), 3, WATER);
                }
                if local && d.enabled(row) {
                    self.button(b, b"", focus == row, false);
                    let (ink, accent) = super::ink(focus == row, false);
                    self.caption(x + b.w - 12, y, 2 * b.w - 60, weapon, 3, ink);
                    self.caption(x + 2 * b.w - 30, y, 30, b">", 3, accent)
                } else {
                    self.rect(x, y - b.h, 2 * b.w, 2 * b.h, INK);
                    self.caption(
                        x + b.w,
                        y,
                        2 * b.w - 24,
                        if awaiting { b"-" } else { weapon },
                        3,
                        ICE,
                    )
                }
            }
        }
        let ready = d.rows - 2;
        if room.multiple_ips {
            let ip = ready - 1;
            self.button(d.rect(ip), room.address, focus == ip, !d.enabled(ip));
        } else {
            self.caption(640, 654, 1072, room.address, 3, ICE);
        }
        self.caption(640, 714, 1080, room.status, 3, WATER);
        self.button(
            d.rect(ready),
            d.label(ready),
            focus == ready,
            !d.enabled(ready),
        );
        self.button(
            d.rect(ready + 1),
            d.label(ready + 1),
            focus == ready + 1,
            false,
        );
        self.caption(
            640,
            873,
            1082,
            if f.connected {
                b"UP / DOWN   MOVE     LEFT / RIGHT   CHANGE     A   SELECT     B   LEAVE"
            } else {
                b"UP / DOWN   MOVE     LEFT / RIGHT   CHANGE     ENTER   SELECT     ESC   LEAVE"
            },
            2,
            BLUE,
        );
    }
}

// Keep the caret and the newest text in view even with a long DNS name.
fn address_field<'a>(buffer: &'a mut [u8; 63], text: &[u8]) -> &'a [u8] {
    if text.len() < buffer.len() {
        return join(buffer, &[text, b"|"]);
    }
    let tail = &text[text.len() - (buffer.len() - 4)..];
    join(buffer, &[b"...", tail, b"|"])
}

#[test]
fn both_pilots_can_read_the_same_custom_id_even_with_a_long_or_missing_name() {
    #[derive(Default)]
    struct Cell(Vec<Vec<u8>>);
    impl Canvas for Cell {
        fn fill(&mut self, _: Rect, _: u32) {}
        fn border(&mut self, _: Border) {}
        fn letters(&mut self, (x, y): (i32, i32), text: &[u8], size: i32, step: i32, _: u32) {
            // Between the MAP divider and the host's picker arrow.
            if (222..630).contains(&x) && (168..248).contains(&y) {
                assert!(x + text.len() as i32 * step <= 630);
                if self.0.is_empty() {
                    assert!(y + 7 * size <= 208);
                } else {
                    assert!(y >= 208 && y + 7 * size <= 248);
                }
                self.0.push(text.to_vec());
            }
        }
    }

    for (host, name, title) in [
        (
            true,
            Some("A VERY LONG MAP NAME FOR PRECINCT ASSAULT V2.1.MIS"),
            "A VERY LONG MAP NAME...V2.1.MIS",
        ),
        (false, Some("RENAMED.MIS"), "RENAMED.MIS"),
        (false, None, "MAP MISSING"),
    ] {
        let label = Lobby::custom_map(name, "f003abcd");
        let room = Lobby {
            host,
            joined: true,
            map: label.as_c_str().to_bytes(),
            ..Lobby::default()
        };
        let d = room.dialog();
        let f = Frame {
            dialog: &d,
            cursor: &Cursor::begin(&d, 0, navigation::Adjustment::IDLE).unwrap(),
            connected: false,
            build: b"",
        };
        let mut cell = Cell::default();
        Paint(&mut cell).lobby(&f, &room);
        assert_eq!(cell.0, [title.as_bytes(), b"CUSTOM ID  f003abcd"]);
    }
}

#[test]
fn address_entry_shows_the_end_of_long_names_and_the_caret() {
    let mut buffer = [0; 63];
    for len in [0, 15, 20, 39, 62, 63, 64, 254] {
        let mut text = vec![b'a'; len];
        if len > 0 {
            text[len - 1] = b'z';
        }
        let shown = address_field(&mut buffer, &text);
        assert_eq!(shown.len(), (len + 1).min(63));
        assert_eq!(shown.starts_with(b"..."), len > 62);
        assert_eq!(shown.last(), Some(&b'|'));
        if len > 0 {
            assert!(shown.ends_with(b"z|"));
        }
    }
}
