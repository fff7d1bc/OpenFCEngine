//! Read the same two control tables the game polls. A controller layout
//! stores one action per button, including explicit unmapped actions.
use crate::{
    config::bindings::Source,
    dialogs::controls::KEY_ROWS,
    input::{
        controller::layout::{OFF, TILT},
        keyboard::{ROW_BYTES, ROWS, TABLE},
    },
    panel::Text,
    profile::settings::Pad,
    records::Records,
};

const COUNT: usize = KEY_ROWS.len();
type Binding = [u32; 2];
pub struct Keyboard {
    keys: [[Binding; COUNT]; 2],
    pub players: usize,
}
impl Keyboard {
    pub fn read(r: Records<'_>, split: bool) -> Self {
        let players = if split { 2 } else { 1 };
        let mut keys = [[[0; 2]; COUNT]; 2];
        for (p, bindings) in keys.iter_mut().take(players).enumerate() {
            for (i, key) in bindings.iter_mut().enumerate() {
                let address = TABLE + (p as u32 * ROWS + i as u32) * ROW_BYTES;
                *key = [r.u32(address), r.u32(address + 4)];
            }
        }
        Self { keys, players }
    }

    pub fn reserved(&self) -> bool {
        self.keys[..self.players]
            .iter()
            .any(|b| b.contains(&[0, 0x77]))
    }
    pub fn names(&self) -> [[Text<16>; COUNT]; 2] {
        self.keys.map(|keys| keys.map(key_name))
    }

    /// Shift and Ctrl match either side. Track physical keys so repeated
    /// bindings highlight every affected row but count each key only once.
    pub fn shared(&self) -> ([u32; 2], usize) {
        if self.players != 2 {
            return ([0, 0], 0);
        }
        let rows = self.keys.map(|keys| {
            let mut rows = [0u32; 256];
            for (i, [device, code]) in keys.into_iter().enumerate() {
                if device != 0 || !(1..=255).contains(&code) {
                    continue;
                }
                let mask = 1 << i;
                if matches!(code, 0x10 | 0x11) {
                    let left = if code == 0x10 { 0xa0 } else { 0xa2 };
                    rows[left] |= mask;
                    rows[left + 1] |= mask;
                } else {
                    rows[code as usize] |= mask;
                }
            }
            rows
        });
        let (mut shared, mut count) = ([0; 2], 0);
        for (&a, &b) in rows[0].iter().zip(&rows[1]) {
            if a != 0 && b != 0 {
                shared[0] |= a;
                shared[1] |= b;
                count += 1;
            }
        }
        (shared, count)
    }
    pub fn caption(&self, source: [Source; 2]) -> Text<96> {
        use Source::*;
        let label = |s| match s {
            Loaded => "LOADED",
            Missing => "MISSING - DEFAULTS",
            Empty => "EMPTY - DEFAULTS",
            Absent => "NO ROWS - DEFAULTS",
            Incomplete => "INCOMPLETE - DEFAULTS",
            Invalid => "INVALID - DEFAULTS",
            ReadError => "READ ERROR - DEFAULTS",
        };
        match source[0] {
            Missing => Text::new(format_args!(
                "CONTROLS.TXT UNAVAILABLE    /    USING DEFAULT KEYS"
            )),
            Empty => Text::new(format_args!(
                "EMPTY CONTROLS.TXT    /    USING DEFAULT KEYS"
            )),
            first if self.players == 2 => Text::new(format_args!(
                "CONTROLS.TXT    P1 {}    /    P2 {}",
                label(first),
                label(source[1])
            )),
            first => Text::new(format_args!(
                "PLAYER ONE    /    CONTROLS.TXT {}",
                label(first)
            )),
        }
    }
}

fn key_name([device, code]: Binding) -> Text<16> {
    let name = match device {
        1 if code <= 16 => return Text::new(format_args!("JOY BUTTON {code}")),
        1 => match code {
            18 => "JOY LEFT",
            19 => "JOY RIGHT",
            20 => "JOY UP",
            21 => "JOY DOWN",
            _ => "JOYSTICK",
        },
        0 => match code {
            0x30..=0x39 | 0x41..=0x5a => return Text::new(format_args!("{}", code as u8 as char)),
            0x60..=0x69 => return Text::new(format_args!("NUM {}", code - 0x60)),
            0x70..=0x87 => return Text::new(format_args!("F{}", code - 0x70 + 1)),
            0x01 => "MOUSE LEFT",
            0x02 => "MOUSE RIGHT",
            0x04 => "MOUSE MIDDLE",
            0x08 => "BACKSPACE",
            0x09 => "TAB",
            0x0d => "ENTER",
            0x10 => "SHIFT",
            0x11 => "CTRL",
            0x12 => "ALT",
            0x13 => "PAUSE",
            0x14 => "CAPS LOCK",
            0x1b => "ESC",
            0x20 => "SPACE",
            0x21 => "PAGE UP",
            0x22 => "PAGE DOWN",
            0x23 => "END",
            0x24 => "HOME",
            0x25 => "LEFT",
            0x26 => "UP",
            0x27 => "RIGHT",
            0x28 => "DOWN",
            0x2c => "PRINT SCREEN",
            0x2d => "INSERT",
            0x2e => "DELETE",
            0x2f => "HELP",
            0x5d => "MENU",
            0x6a => "NUM MULTIPLY",
            0x6b => "NUM PLUS",
            0x6d => "NUM MINUS",
            0x6e => "NUM DECIMAL",
            0x6f => "NUM DIVIDE",
            0x90 => "NUM LOCK",
            0x91 => "SCROLL LOCK",
            0xa0 => "LEFT SHIFT",
            0xa1 => "RIGHT SHIFT",
            0xa2 => "LEFT CTRL",
            0xa3 => "RIGHT CTRL",
            0xa4 => "LEFT ALT",
            0xa5 => "RIGHT ALT",
            0xba => "SEMICOLON",
            0xbb => "EQUALS",
            0xbc => "COMMA",
            0xbd => "MINUS",
            0xbe => "PERIOD",
            0xbf => "SLASH",
            0xc0 => "GRAVE",
            0xdb => "LEFT BRACKET",
            0xdc => "BACKSLASH",
            0xdd => "RIGHT BRACKET",
            0xde => "APOSTROPHE",
            _ => return Text::new(format_args!("VK {code}")),
        },
        _ => "OTHER DEVICE",
    };
    Text::new(format_args!("{name}"))
}

pub const UNUSED: u8 = u8::MAX;
const ACTIONS: u8 = 10;
pub(super) const BUTTON_NAMES: [&str; 12] = [
    "A",
    "B",
    "X",
    "Y",
    "LB",
    "RB",
    "LT",
    "RT",
    "BACK",
    "R STICK L/R",
    "L3 CLICK",
    "R3 CLICK",
];
impl Pad {
    pub fn button(&self, action: u8) -> Option<usize> {
        self.binding.iter().position(|&b| b == action)
    }
    pub fn label(&self, action: u8) -> &'static str {
        self.button(action)
            .map_or("UNMAPPED", |index| BUTTON_NAMES[index])
    }
    pub fn unbind(&mut self, action: u8) -> bool {
        if self.unbound().is_none() || action >= ACTIONS {
            return false;
        }
        if let Some(index) = self.button(action) {
            self.binding[index] = UNUSED
        }
        true
    }
    /// Return the displaced assignment for the preview. An unbound action
    /// only claims the target and leaves the displaced action unassigned.
    pub fn assign(&mut self, action: u8, index: usize) -> Option<u8> {
        if self.unbound().is_none() || action >= ACTIONS || (index == TILT && self.right != OFF) {
            return None;
        }
        let old = *self.binding.get(index)?;
        if let Some(first) = self.button(action) {
            self.binding[first] = old
        }
        self.binding[index] = action;
        Some(old)
    }
    pub fn swap(&mut self, a: u8, b: u8) -> bool {
        if self.unbound().is_none() || a >= ACTIONS || b >= ACTIONS {
            return false;
        }
        let (first, second) = (self.button(a), self.button(b));
        if let Some(i) = first {
            self.binding[i] = b
        }
        if let Some(i) = second {
            self.binding[i] = a
        }
        true
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn supported_pc_keys_and_joysticks_fit_the_panel() {
        for n in 0..=255 {
            let label = key_name([0, n]);
            let bytes = label.as_c_str().to_bytes();
            assert!(
                !bytes.is_empty()
                    && bytes
                        .iter()
                        .all(|c| c.is_ascii_uppercase() || c.is_ascii_digit() || *c == b' ')
            );
        }
        for (input, expected) in [
            ([0, 0x1b], "ESC"),
            ([0, 0x31], "1"),
            ([0, 0x61], "NUM 1"),
            ([0, 0x6b], "NUM PLUS"),
            ([0, 0x70], "F1"),
            ([0, 0x7b], "F12"),
            ([0, 0x87], "F24"),
            ([0, 0xdd], "RIGHT BRACKET"),
            ([0, 321], "VK 321"),
            ([0, u32::MAX], "VK 4294967295"),
            ([1, 0], "JOY BUTTON 0"),
            ([1, 16], "JOY BUTTON 16"),
            ([1, 18], "JOY LEFT"),
            ([1, 21], "JOY DOWN"),
            ([1, 87], "JOYSTICK"),
            ([u32::MAX, 87], "OTHER DEVICE"),
        ] {
            assert_eq!(key_name(input).as_c_str().to_bytes(), expected.as_bytes())
        }
    }
    #[test]
    fn physical_shared_keys_keep_both_columns() {
        crate::records::fixture(0x510000, 0x10000, |r| {
            for (generic, left) in [(0x10, 0xa0), (0x11, 0xa2)] {
                for p in 0..2 {
                    let mut k = Keyboard::read(r, true);
                    k.keys[p][0] = [0, left];
                    k.keys[1 - p][13] = [0, left + 1];
                    assert_eq!(k.shared(), ([0, 0], 0));
                    k.keys[p][0] = [0, generic];
                    assert_eq!(k.shared().1, 1);
                    k.keys[1 - p][2] = [0, left];
                    k.keys[1 - p][3] = [0, left];
                    k.keys[p][4] = [0, left];
                    k.keys[p][5] = [1, left + 1];
                    let (mask, count) = k.shared();
                    assert_eq!((mask[p], mask[1 - p], count), (17, 12 | (1 << 13), 2));
                    k.keys[1 - p][1] = [0, generic];
                    assert_eq!(k.shared().0[1 - p], 14 | (1 << 13));
                }
            }
            r.set_u32(TABLE + 4, 0x77);
            let k = Keyboard::read(r, false);
            assert!(k.reserved());
            assert_eq!(k.shared(), ([0, 0], 0));
            assert_eq!(k.names()[0][0].as_c_str(), c"F8");
            assert!(
                k.caption([Source::Missing; 2])
                    .as_c_str()
                    .to_bytes()
                    .starts_with(b"CONTROLS.TXT UNAVAILABLE")
            );
        })
    }
    #[test]
    fn layouts_keep_unmapped_buttons_and_reserve_the_tilt_slot() {
        let mut pad = Pad::PRESETS[0];
        assert_eq!(pad.assign(7, 4), Some(4));
        assert_eq!((pad.label(7), pad.label(4)), ("LB", "RT"));
        assert!(pad.unbind(4) && pad.swap(4, 7));
        assert_eq!((pad.label(7), pad.label(4)), ("UNMAPPED", "LB"));
        assert_eq!(pad.assign(7, 11), Some(3));
        assert_eq!(pad.label(3), "UNMAPPED");
        pad.right = 0;
        assert_eq!(pad.assign(7, TILT), None);
        assert!(pad.unbound().is_some());
    }
}
