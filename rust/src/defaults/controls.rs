//! File tokens and fallback controls. Store the fallback actions in file order.
//! Live play translates the pairs to its own polling order after import.
use super::{KEYBOARD, UNKNOWN, World};

const PRESETS: u32 = 0x48afb8;
const SEPARATOR: u32 = 0x48af84;
const KEY_NAMES: u32 = 0x48b2e8;
const DEVICE_NAMES: u32 = 0x48b488;
const PAD_NAMES: u32 = 0x48b498;
const INKS: u32 = 0x48b2b0;

// Forward, back, turn R/L, gun, use, special, jump, map, camera,
// strafe L/R, heavy and target. The fifteenth pair is reserved.
const KEYBOARD_PRESETS: [[u8; 14]; 2] = [
    [
        104, 101, 102, 100, 32, 98, 17, b'Z', b'M', 9, 103, 105, 18, 96,
    ],
    [
        104, 101, 102, 100, 106, 96, 107, 111, 98, 110, 103, 105, 109, 97,
    ],
];
const SONY: [u8; 14] = [20, 21, 19, 18, 0, 4, 2, 3, 8, 9, 6, 7, 1, 5];
const SEGA: [u8; 14] = [20, 21, 19, 18, 1, 7, 2, 3, 8, 9, 4, 5, 0, 6];

const KEYS: &[(&str, u32)] = &[
    ("Left", 37),
    ("Right", 39),
    ("Up", 38),
    ("Down", 40),
    ("NumPad0", 96),
    ("NumPad1", 97),
    ("NumPad2", 98),
    ("NumPad3", 99),
    ("NumPad4", 100),
    ("NumPad5", 101),
    ("NumPad6", 102),
    ("NumPad7", 103),
    ("NumPad8", 104),
    ("NumPad9", 105),
    ("NumPad -", 109),
    ("+", 107),
    ("*", 106),
    ("NumPad /", 111),
    ("Ctrl", 17),
    ("LShift", 160),
    ("RShift", 161),
    ("LCtrl", 162),
    ("RCtrl", 163),
    ("F5", 116),
    ("F6", 117),
    ("F7", 118),
    ("F8", 119),
    // Write the first match. A literal space is also valid on read.
    ("Space", 32),
    (" ", 32),
    ("End", 35),
    ("Home", 36),
    ("Insert", 45),
    ("Delete", 46),
    ("Help", 47),
    ("Tab", 9),
    ("Alt", 18),
    ("Backspace", 8),
    ("Page Up", 33),
    ("Page Down", 34),
    ("NumPad .", 110),
    ("Menu", 93),
    ("=", 0xbb),
    (",", 0xbc),
    ("-", 0xbd),
    (".", 0xbe),
    // Preserve the original bracket pairing even on a US keyboard.
    ("]", 0xdb),
    ("[", 0xdd),
    ("'", 0xde),
    ("\\", 0xdc),
    ("/", 0xbf),
    (";", 0xba),
    ("\x60", 0xc0),
];

impl World<'_> {
    pub fn controls(&mut self) {
        self.device_defaults();
        self.key_names();
        self.palette();
        // Reflect the sampled strip around the ring. Bits mirror X, mirror Z
        // and exchange the axes, in that order. The southern sweep reverses.
        self.words(0x48b780, &[0, 1, 4, 5, 3, 7, 2, 6]);
    }

    fn device_defaults(&mut self) {
        self.bytes(0x489920, &[1]);
        self.word(0x489924, 0x48aedc);
        self.bytes(0x489928, &[1]);
        for (slot, len, label) in [
            (0x48aedc, 20, "Normal Window Class"),
            (
                0x48aef0,
                60,
                "DirectDraw can't use this mode. Try another resolution.",
            ),
            (0x48af2c, 8, "Display"),
            (0x48af34, 4, "bmp"),
            (0x48af38, 20, "Check febmp.bin."),
            (0x48af4c, 20, "Image unavailable"),
            (0x48af60, 8, "OFC2"),
            (0x48af68, 16, "Thrash Window"),
            (SEPARATOR, 4, "\\"),
            (0x48b2d8, 16, "GlblData"),
            (0x48b758, 8, "%s: %c"),
            (0x48b760, 8, "%s: %s"),
            (0x48b768, 16, "controls.txt"),
            (0x48b778, 8, "wt"),
            (0x48b290, 16, "Gamepad:Sega"),
            (0x48b2a0, 16, "Gamepad:Sony"),
        ] {
            self.text(slot, len, label);
        }
        // Shared pause and escape, then the three preset names.
        self.words(
            0x48af98,
            &[0, b'P' as u32, 0, 27, KEYBOARD, 0x48b2a0, 0x48b290, 3],
        );
        for (seat, keyboard) in KEYBOARD_PRESETS.into_iter().enumerate() {
            for (preset, codes) in [keyboard, SONY, SEGA].into_iter().enumerate() {
                let first = PRESETS + (seat * 3 + preset) as u32 * 15 * 8;
                let is_pad = u32::from(preset != 0);
                for (i, key) in codes.into_iter().enumerate() {
                    self.words(first + 8 * i as u32, &[is_pad, key.into()]);
                }
            }
        }
    }

    // Labels grow backwards in padded slots. The lookup rows grow forwards.
    fn key_names(&mut self) {
        let mut end = 0x48b758;
        for (i, &(name, code)) in KEYS.iter().enumerate() {
            let slot = if code == 0xdc {
                SEPARATOR
            } else {
                self.prepend(&mut end, name)
            };
            self.words(KEY_NAMES + 8 * i as u32, &[slot, code]);
            if i < 4 {
                self.words(PAD_NAMES + 8 * i as u32, &[slot, 18 + i as u32]);
            }
        }
        let joystick = self.prepend(&mut end, "Joystick");
        let mouse = self.prepend(&mut end, "Mouse");
        self.words(DEVICE_NAMES, &[KEYBOARD, joystick, mouse]);
        for button in 0..=16 {
            let slot = self.format_label(&mut end, format_args!("Button{button}"));
            self.words(PAD_NAMES + 8 * (4 + button), &[slot, button]);
        }
        self.words(0x48b540, &[UNKNOWN, b'0' as u32]);
        assert!(end >= 0x48b548);
    }

    fn palette(&mut self) {
        // RGB555. Entry zero stays black. Only the first 16 entries are
        // converted when playing on a 565 surface.
        let colors = [
            [31, 10, 10],
            [10, 31, 10],
            [10, 10, 31],
            [16, 16, 16],
            [31, 0, 0],
            [0, 31, 0],
            [0, 0, 31],
            [31, 31, 31],
            [31, 31, 0],
            [31, 0, 31],
            [0, 31, 31],
            [24, 16, 0],
            [20, 0, 20],
            [0, 20, 20],
            [19, 25, 25],
            [11, 23, 31],
            [31, 31, 31],
            [31, 31, 31],
            [31, 31, 31],
        ];
        for (i, [red, green, blue]) in colors.into_iter().enumerate() {
            self.half(INKS + 2 * (i as u32 + 1), (red << 10) | (green << 5) | blue);
        }
    }
}
