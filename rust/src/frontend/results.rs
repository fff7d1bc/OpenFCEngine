//! Local Assault keeps updating while the results are visible. A click
//! contributes a normal one-sample action, just like pressing a key.
use super::controls::Keyboard;
use crate::{
    dialogs::{
        Dialog, Page,
        navigation::{Action, Adjustment, Cursor},
    },
    input::{
        Actions,
        device::Pointer,
        edges::Key,
        keyboard::{BUTTONS, CAMERA_SLOT, MAP_SLOT},
        scan::Scan,
    },
    panel::{MAX_ROWS, Text},
    records::Records,
};

#[derive(Clone, Copy)]
pub(crate) struct Buttons {
    pub cursor: Cursor,
    pub footer: Footer,
    split: bool,
    pending: u32,
}

#[derive(Clone, Copy)]
pub(crate) struct Footer {
    primary: &'static [u8],
    hints: [Text<40>; 2],
}

impl Footer {
    /// Apply to a display copy so a controller can join or leave on this screen.
    /// Ask the input layout which button works, including the Back fallback.
    #[cfg(any(test, not(feature = "module-tests")))]
    pub fn with_pad(mut self, pad: crate::profile::settings::Pad) -> Self {
        use super::controls::BUTTON_NAMES;

        for (hint, action) in self.hints.iter_mut().zip([Actions::MAP, Actions::CAMERA]) {
            let Some(i) = (0..BUTTON_NAMES.len())
                .filter(|&i| pad.board_action(1 << i) == action)
                .max_by_key(|&i| pad.buttons(1 << i) == action)
            else {
                continue;
            };
            let keys = hint.as_c_str().to_str().unwrap_or_default();
            // At the smallest caption size a button fits 32 characters.
            if keys.len() + 3 + BUTTON_NAMES[i].len() <= 32 {
                *hint = Text::new(format_args!("{keys} / {}", BUTTON_NAMES[i]));
            }
        }
        self
    }

    pub fn view(&self) -> Dialog<'_> {
        let mut d = Dialog {
            rows: 2,
            page: Page::Results,
            ..Dialog::default()
        };
        d.labels[..2].copy_from_slice(&[self.primary, b"MAIN MENU"]);
        let mut hints = [b"".as_slice(); MAX_ROWS];
        for (line, text) in hints.iter_mut().zip(&self.hints) {
            *line = text.as_c_str().to_bytes();
        }
        d.hints = Some(hints);
        d
    }
}

impl Buttons {
    pub fn new(keys: &Keyboard, won: bool, custom: bool) -> Option<Self> {
        let split = keys.players == 2;
        let primary: &[u8] = if split || (won && custom) {
            b"REMATCH"
        } else if won {
            b"CONTINUE"
        } else {
            b"RETRY"
        };
        let names = keys.names();
        let hint = |slot: u32, action: &str| {
            let name = |p: usize| {
                names[p][slot as usize]
                    .as_c_str()
                    .to_str()
                    .unwrap_or_default()
            };
            if split && name(0) != name(1) {
                Text::new(format_args!("{} / {}", name(0), name(1)))
            } else {
                Text::new(format_args!("{action}   {}", name(0)))
            }
        };
        let footer = Footer {
            primary,
            hints: [hint(MAP_SLOT, "MAP"), hint(CAMERA_SLOT, "CAMERA")],
        };
        Some(Self {
            cursor: Cursor::begin(&footer.view(), 0, Adjustment::IDLE)?,
            footer,
            split,
            pending: 0,
        })
    }

    fn select(&mut self, action: Action) {
        if self.pending == 0 {
            self.pending = match action {
                Action::Leave(0) => Actions::MAP,
                Action::Leave(1) => Actions::CAMERA,
                _ => 0,
            };
        }
    }

    /// Only capture a press inside a button. Release still updates the
    /// desktop in case the physical button was held as combat ended.
    pub fn pointer(&mut self, action: Pointer, x: i32, y: i32) -> bool {
        let d = self.footer.view();
        let (x, y) = (f64::from(x), f64::from(y));
        match action {
            Pointer::Move => self.cursor.motion(&d, x, y),
            Pointer::Press => {
                self.cursor.press(&d, x, y);
                return self.cursor.layout.hit(&d, x, y) >= 0;
            }
            Pointer::Release => {
                let choice = self.cursor.release(&d, x, y);
                self.select(choice);
            }
            Pointer::Other => {}
        }
        false
    }

    pub fn key(&mut self, key: Key) {
        // Tab is the default Map binding. Escape still opens Pause.
        if key.down
            && !key.repeat
            && matches!(
                key.scan,
                Scan::LEFT
                    | Scan::RIGHT
                    | Scan::UP
                    | Scan::DOWN
                    | Scan::RETURN
                    | Scan::KEYPAD_ENTER
            )
        {
            let action = self
                .cursor
                .key(&self.footer.view(), key.scan, key.modifiers, false);
            self.select(action);
        }
    }

    pub fn blur(&mut self) {
        self.cursor.blur(&self.footer.view());
        self.pending = 0;
    }

    /// Contribute to the recorded input before either pilot's latch advances.
    pub fn merge(&mut self, r: Records<'_>) -> bool {
        let choice = core::mem::take(&mut self.pending);
        if choice == 0 {
            return false;
        }
        // Either player's configured shortcut wins over menu navigation.
        let first = r.u32(BUTTONS);
        let second = if self.split { r.u32(BUTTONS + 4) } else { 0 };
        if (first | second) & (Actions::MAP | Actions::CAMERA) != 0 {
            return false;
        }
        r.set_u32(BUTTONS, first | choice);
        true
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{
        input::{
            desktop::Desktop,
            keyboard::{ROW_BYTES, ROWS, TABLE},
            scan::Modifiers,
        },
        records::fixture,
    };

    fn with_keys(f: impl FnOnce(Records<'_>)) {
        fixture(0x510000, 0x10000, |r| {
            for (p, map, camera) in [(0, 0x09, b'E'), (1, b'K', b'J')] {
                let offset = TABLE + ROWS * ROW_BYTES * p + 4;
                r.set_u32(offset + ROW_BYTES * MAP_SLOT, map.into());
                r.set_u32(offset + ROW_BYTES * CAMERA_SLOT, camera.into());
            }
            f(r)
        });
    }

    fn key(scan: Scan) -> Key {
        Key {
            scan,
            modifiers: Modifiers(0),
            down: true,
            repeat: false,
            from_pad: false,
        }
    }

    #[test]
    fn the_main_action_describes_the_next_visit_and_uses_actual_bindings() {
        with_keys(|r| {
            let solo = Keyboard::read(r, false);
            let split = Keyboard::read(r, true);
            for (keys, won, custom, label) in [
                (&solo, true, false, "CONTINUE"),
                (&solo, false, false, "RETRY"),
                (&solo, false, true, "RETRY"),
                (&solo, true, true, "REMATCH"),
                (&split, true, false, "REMATCH"),
                (&split, false, false, "REMATCH"),
            ] {
                let buttons = Buttons::new(keys, won, custom).unwrap();
                let d = buttons.footer.view();
                assert_eq!(d.label(0), label.as_bytes());
                assert_eq!(d.label(1), b"MAIN MENU");
                if keys.players == 1 {
                    assert_eq!(d.hint(0), b"MAP   TAB");
                    assert_eq!(d.hint(1), b"CAMERA   E");
                } else {
                    assert_eq!(d.hint(0), b"TAB / K");
                    assert_eq!(d.hint(1), b"E / J");
                }
            }
        });
    }

    #[test]
    fn shared_keys_appear_once_and_pad_hints_follow_the_bindings() {
        use crate::profile::settings::Pad;

        with_keys(|r| {
            for slot in [MAP_SLOT, CAMERA_SLOT] {
                let first = TABLE + ROW_BYTES * slot + 4;
                r.set_u32(first + ROW_BYTES * ROWS, r.u32(first));
            }
            let b = Buttons::new(&Keyboard::read(r, true), false, false).unwrap();
            let mut pad = Pad::PRESETS[0];
            let standard = b.footer.with_pad(pad);
            assert_eq!(standard.view().hint(0), b"MAP   TAB / R3 CLICK");
            assert_eq!(standard.view().hint(1), b"CAMERA   E / BACK");
            pad.binding.swap(8, 11);
            let swapped = b.footer.with_pad(pad);
            assert_eq!(swapped.view().hint(0), b"MAP   TAB / BACK");
            assert_eq!(swapped.view().hint(1), b"CAMERA   E / R3 CLICK");
            pad.binding.fill(u8::MAX);
            let cleared = b.footer.with_pad(pad);
            assert_eq!(cleared.view().hint(0), b"MAP   TAB");
            assert_eq!(cleared.view().hint(1), b"CAMERA   E / BACK");
            assert_eq!(b.footer.view().hint(1), b"CAMERA   E");
        });
    }

    #[test]
    fn clicks_require_a_matching_press_and_release_and_only_contribute_once() {
        with_keys(|r| {
            let mut b = Buttons::new(&Keyboard::read(r, false), true, false).unwrap();
            assert!(!b.pointer(Pointer::Press, 320, 434));
            b.pointer(Pointer::Release, 220, 434);
            assert!(b.pointer(Pointer::Press, 220, 434));
            assert!(!b.merge(r));
            b.pointer(Pointer::Release, 420, 434);
            assert!(!b.merge(r));
            for (x, action) in [(420, Actions::CAMERA), (220, Actions::MAP)] {
                r.set_u32(BUTTONS, Actions::FORWARD);
                assert!(b.pointer(Pointer::Press, x, 434));
                assert!(!b.pointer(Pointer::Release, x, 434));
                assert!(b.merge(r));
                assert_eq!(r.u32(BUTTONS), Actions::FORWARD | action);
                r.set_u32(BUTTONS, 0);
                assert!(!b.merge(r));
            }
        });
    }

    #[test]
    fn shortcuts_win_over_return_only_for_participating_pilots() {
        with_keys(|r| {
            for split in [true, false] {
                let mut b = Buttons::new(&Keyboard::read(r, split), false, false).unwrap();
                b.key(key(Scan::TAB));
                assert_eq!(b.cursor.focus, 0);
                b.key(key(Scan::RIGHT));
                b.key(key(Scan::RETURN));
                r.set_u32(BUTTONS, Actions::MAP);
                assert!(!b.merge(r));
                r.set_u32(BUTTONS, 0);
                assert!(!b.merge(r));
                r.set_u32(BUTTONS + 4, Actions::MAP);
                b.key(key(Scan::KEYPAD_ENTER));
                assert_eq!(b.merge(r), !split);
                assert_eq!(r.u32(BUTTONS), if split { 0 } else { Actions::CAMERA });
                assert_eq!(r.u32(BUTTONS + 4), Actions::MAP);
            }
        });
    }

    #[test]
    fn focus_loss_cancels_both_a_press_and_an_unpublished_choice() {
        with_keys(|r| {
            let mut d = Desktop::new();
            d.results = Buttons::new(&Keyboard::read(r, false), true, false);
            d.results
                .as_mut()
                .unwrap()
                .pointer(Pointer::Press, 220, 434);
            d.bind(key(Scan::RETURN), false);
            d.lose_focus();
            let b = d.results.as_mut().unwrap();
            b.pointer(Pointer::Release, 220, 434);
            b.key(Key {
                repeat: true,
                ..key(Scan::RETURN)
            });
            assert!(!b.merge(r));
            d.begin(640, 480);
            assert!(d.results.is_none());
        });
    }
}
