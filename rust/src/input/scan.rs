//! SDL physical key identifiers follow the USB keyboard usage page.
//! The existing controls file instead stores PC virtual key bytes.
//! Number row and keypad digits, and the two Return keys, need distinct
//! identities until shortcut selection is complete.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct Scan(pub u32);

impl Scan {
    pub const A: Self = Self(4);
    pub const C: Self = Self(6);
    pub const N: Self = Self(17);
    pub const E: Self = Self(8);
    pub const Q: Self = Self(20);
    pub const W: Self = Self(26);
    pub const Z: Self = Self(29);
    pub const BACKSPACE: Self = Self(42);
    pub const HOME: Self = Self(74);
    pub const END: Self = Self(77);
    pub const PAGE_UP: Self = Self(75);
    pub const PAGE_DOWN: Self = Self(78);
    pub const DELETE: Self = Self(76);
    pub const RIGHT: Self = Self(79);
    pub const LEFT: Self = Self(80);
    pub const DOWN: Self = Self(81);
    pub const UP: Self = Self(82);
    pub const EXECUTE: Self = Self(116);

    pub const TAB: Self = Self(43);
    pub const LEFT_CTRL: Self = Self(224);
    pub const RIGHT_CTRL: Self = Self(228);
    pub const LEFT_SHIFT: Self = Self(225);
    pub const RIGHT_SHIFT: Self = Self(229);
    pub const MENU: Self = Self(118);
    pub const APPLICATION: Self = Self(101);
    pub const HELP: Self = Self(117);
    pub const RETURN: Self = Self(40);
    pub const ESCAPE: Self = Self(41);
    pub const SPACE: Self = Self(44);
    pub const KEYPAD_ENTER: Self = Self(88);
    pub const F8: Self = Self(65);
    pub const F9: Self = Self(66);
    pub const F11: Self = Self(68);
    pub const F12: Self = Self(69);

    pub fn control_or_gui(self) -> bool {
        matches!(self.0, 224 | 227 | 228 | 231)
    }
    pub fn opening_key(self) -> Option<u32> {
        match self {
            Self::ESCAPE => Some(1),
            Self::SPACE => Some(2),
            Self::RETURN => Some(3),
            Self::KEYPAD_ENTER => Some(4),
            _ => None,
        }
    }

    /// The presenter reports generic Shift, Control and Alt keys.
    /// The session also captures side-specific bindings when enabled.
    pub fn binding(self) -> u8 {
        match self.0 {
            n @ 4..=29 => b'A' + (n - 4) as u8,
            n @ 30..=38 => b'1' + (n - 30) as u8,
            39 => b'0',
            40 | 88 => 13, // Return, keypad Enter
            41 => 27,
            42 => 8,
            43 => 9,
            44 => 32,
            45 => 189,
            46 => 187,
            47 => 219,
            48 => 221,
            49 => 220, // - = [ ] backslash
            51 => 186,
            52 => 222,
            53 => 192,
            54 => 188,
            55 => 190,
            56 => 191,
            57 => 20,                            // Caps Lock
            n @ 58..=69 => 112 + (n - 58) as u8, // F1..F12
            72 => 19,                            // Pause
            73 => 45,
            74 => 36,
            75 => 33,
            76 => 46,
            77 => 35,
            78 => 34, // Insert through Page Down
            79 => 39,
            80 => 37,
            81 => 40,
            82 => 38, // right, left, down, up
            84 => 111,
            85 => 106,
            86 => 109,
            87 => 107, // keypad / * - +
            n @ 89..=97 => 97 + (n - 89) as u8,
            98 => 96,
            99 => 110,
            224 | 228 => 17,
            225 | 229 => 16,
            226 | 230 => 18,
            _ => 0,
        }
    }
}

#[derive(Clone, Copy, Debug, Default)]
pub struct Modifiers(pub u32);
impl Modifiers {
    pub fn shift(self) -> bool {
        self.0 & 3 != 0
    }
    pub fn ctrl(self) -> bool {
        self.0 & 0x00c0 != 0
    }
    pub fn alt(self) -> bool {
        self.0 & 0x0300 != 0
    }
    pub fn gui(self) -> bool {
        self.0 & 0x0c00 != 0
    }
    pub fn modified(self) -> bool {
        self.ctrl() || self.alt() || self.gui()
    }
}
