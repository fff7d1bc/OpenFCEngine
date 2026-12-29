//! Read both players from one PC text stream. Import an entire 14-row set
//! or publish its original 15-row fallback, including the reserved pair.
use crate::{
    input::keyboard::{ROW_BYTES, ROWS, TABLE},
    records::Records,
};

const PRESETS: u32 = 0x4a01b0;
const PRESET_TABLE: u32 = 0x48afb8;
const PRESET_ROWS: u32 = 15;
const ACTIONS: usize = 14;
const PREVIEW: [u8; ACTIONS] = [
    0x26, 0x28, 0x27, 0x25, b'Z', b'A', b'C', 0x20, 0x09, b'E', b'Q', b'W', b'X', b'S',
];
const _: () = assert!(ACTIONS + 1 == PRESET_ROWS as usize);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
#[repr(i32)]
pub enum Source {
    Loaded,
    Missing,
    Empty,
    Absent,
    Incomplete,
    Invalid,
    ReadError,
}

impl Source {
    pub fn name(self) -> &'static str {
        match self {
            Self::Loaded => "loaded",
            Self::Missing => "missing",
            Self::Empty => "empty",
            Self::Absent => "absent",
            Self::Incomplete => "incomplete",
            Self::Invalid => "invalid",
            Self::ReadError => "read-error",
        }
    }
}

pub trait File {
    fn read(&mut self) -> Option<u8>;
    fn put_back(&mut self, byte: u8);
    fn failed(&self) -> bool;
}

fn code(r: Records<'_>, device: u32, name: &[u8]) -> Option<u32> {
    let names = if device == 0 {
        0x48b2e8..0x48b488
    } else {
        0x48b498..0x48b540
    };
    for key in names.step_by(ROW_BYTES as usize) {
        let entry = r.u32(key);
        if name
            .iter()
            .copied()
            .chain([0])
            .enumerate()
            .all(|(i, b)| r.u8(entry + i as u32) == b)
        {
            return Some(r.u32(key + 4));
        }
    }
    None
}

fn parse(line: &[u8], lookup: impl FnOnce(u32, &[u8]) -> Option<u32>) -> Option<[u32; 2]> {
    let line = line.strip_suffix(b"\n").unwrap_or(line);
    let line = line.strip_suffix(b"\r").unwrap_or(line);
    let (device, name) = if let Some(name) = line.strip_prefix(b"Keyboard: ") {
        (0, name)
    } else {
        (1, line.strip_prefix(b"Joystick: ")?)
    };
    if name.is_empty() || name.contains(&0) {
        return None;
    }
    if device == 0
        && let [c] = name
        && (c.is_ascii_uppercase() || c.is_ascii_digit())
    {
        return Some([0, u32::from(*c)]);
    }
    Some([device, lookup(device, name)?])
}

/// Translate only CRLF, preserving a lone CR. Ctrl-Z remains at EOF for
/// the second player as well, even with invisible garbage after it.
fn chunk(file: &mut impl File, out: &mut [u8]) -> usize {
    let mut used = 0;
    for byte in out {
        let Some(mut c) = file.read() else {
            break;
        };
        if c == 0x1a {
            file.put_back(c);
            break;
        }
        if c == b'\r'
            && let Some(next) = file.read()
        {
            if next == b'\n' {
                c = next;
            } else {
                file.put_back(next);
            }
        }
        *byte = c;
        used += 1;
        if c == b'\n' {
            break;
        }
    }
    used
}

fn read_set(
    file: &mut impl File,
    reads: &mut usize,
    player: usize,
    out: &mut [[u32; 2]; ACTIONS],
    lookup: impl Fn(u32, &[u8]) -> Option<u32>,
) -> Source {
    let mut rows = 0;
    let mut invalid = false;
    let mut continued = false;
    let mut buffer = [0; 79];
    while rows < ACTIONS && *reads < 256 {
        *reads += 1;
        let n = chunk(file, &mut buffer);
        if n == 0 {
            break;
        }
        if n == buffer.len() && buffer[n - 1] != b'\n' {
            invalid = true;
            continued = true;
            continue;
        }
        if !continued && let Some(binding) = parse(&buffer[..n], &lookup) {
            out[rows] = binding;
        } else {
            invalid = true;
        }
        continued = false;
        rows += 1;
    }
    if file.failed() || (*reads == 256 && rows < ACTIONS) {
        return Source::ReadError;
    }
    if invalid {
        return Source::Invalid;
    }
    match rows {
        0 if player == 0 => Source::Empty,
        0 => Source::Absent,
        ACTIONS => Source::Loaded,
        _ => Source::Incomplete,
    }
}

pub fn load(r: Records<'_>, mut file: Option<impl File>) -> [Source; 2] {
    let mut status = [Source::Missing; 2];
    let mut reads = 0;
    for player in 0..2 {
        let mut set = [[0; 2]; ACTIONS];
        if let Some(file) = file.as_mut() {
            let source = read_set(file, &mut reads, player, &mut set, |device, name| {
                code(r, device, name)
            });
            status[player] = if player == 1 && status[0] == Source::Empty {
                Source::Empty
            } else {
                source
            };
        }
        let dest = TABLE + player as u32 * ROWS * ROW_BYTES;
        if status[player] == Source::Loaded {
            for (i, [kind, code]) in set.into_iter().enumerate() {
                let key = dest + i as u32 * ROW_BYTES;
                r.set_u32(key, kind);
                r.set_u32(key + 4, code);
            }
        } else {
            let preset = r.u32(PRESETS + player as u32 * 4);
            let base = PRESET_TABLE + (player as u32 * 3 + preset) * PRESET_ROWS * ROW_BYTES;
            r.copy(base, dest, (PRESET_ROWS * ROW_BYTES) as usize);
            if player == 0 && preset == 0 {
                for (i, key) in PREVIEW.into_iter().enumerate() {
                    r.set_u32(dest + i as u32 * ROW_BYTES + 4, u32::from(key));
                }
            }
        }
    }
    status
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    use alloc::vec::Vec;

    struct Bytes {
        raw: Vec<u8>,
        at: usize,
        fault: usize,
    }
    impl File for Bytes {
        fn read(&mut self) -> Option<u8> {
            let c = *self.raw.get(self.at)?;
            self.at += 1;
            Some(c)
        }
        fn put_back(&mut self, b: u8) {
            self.at -= 1;
            assert_eq!(self.raw[self.at], b);
        }
        fn failed(&self) -> bool {
            self.at >= self.fault
        }
    }
    fn file(raw: Vec<u8>) -> Bytes {
        Bytes {
            raw,
            at: 0,
            fault: usize::MAX,
        }
    }

    #[test]
    fn names_are_case_sensitive_and_keep_device_and_punctuation() {
        let lookup = |device, name: &[u8]| match (device, name) {
            (0, b" " | b"Space") => Some(0x20),
            (0, b"NumPad -") => Some(0x6d),
            (0, b"Up") => Some(0x26),
            (1, b"Up") => Some(20),
            (1, b"Button0") => Some(0),
            (1, b"Button16") => Some(16),
            _ => None,
        };
        let valid = [
            "Keyboard: Up\r\n",
            "Keyboard: A\n",
            "Keyboard:  \n",
            "Keyboard: Space\n",
            "Keyboard: NumPad -\n",
            "Keyboard: 0\n",
            "Keyboard: 9\n",
            "Joystick: Up\n",
            "Joystick: Button0\n",
            "Joystick: Button16\n",
            "Keyboard: A\n",
            "Keyboard: X\n",
            "Keyboard: Z\n",
            "Keyboard: W",
        ];
        let mut input = file(valid.concat().into_bytes());
        let mut out = [[0; 2]; 14];
        let mut reads = 0;
        assert_eq!(
            read_set(&mut input, &mut reads, 0, &mut out, lookup),
            Source::Loaded
        );
        for (i, code) in [
            0x26, 65, 0x20, 0x20, 0x6d, 48, 57, 20, 0, 16, 65, 88, 90, 87,
        ]
        .into_iter()
        .enumerate()
        {
            assert_eq!(out[i], [u32::from((7..=9).contains(&i)), code]);
        }
        assert_eq!(
            read_set(&mut input, &mut reads, 1, &mut out, lookup),
            Source::Absent
        );
        for n in 1..valid.len() {
            let mut input = file(valid[..n].concat().into_bytes());
            assert_eq!(
                read_set(&mut input, &mut 0, 1, &mut out, lookup),
                Source::Incomplete
            );
        }
        let mut continued = b"A".repeat(79 * 2);
        continued.extend_from_slice(b"Keyboard: A\n");
        let mut reads = 0;
        assert_eq!(
            read_set(&mut file(continued), &mut reads, 1, &mut out, lookup),
            Source::Invalid
        );
        assert_eq!(reads, 4);
        for invalid in [
            "",
            "\n",
            "Keyboard:",
            "Keyboard: ",
            "Keyboard:Up",
            "Keyboard: bad",
            "keyboard: M",
            "Keyboard: X1",
            "Keyboard: Z ",
            "Mouse: Up",
            "Joystick: 1",
            "Joystick: Button17",
            "Keyboard: a",
            "Keyboard: UP",
            "keyboard: A",
            "Keyboard: A\0",
            "Joystick: A",
            "Joystick: Button1",
        ] {
            assert_eq!(parse(invalid.as_bytes(), lookup), None);
        }
    }

    #[test]
    fn shared_read_budget_dos_eof_and_per_player_fallback() {
        fixture(0x480000, 0xb0000, |r| {
            let input = |bytes| load(r, Some(file(bytes)));
            assert_eq!(input(Vec::new()), [Source::Empty; 2]);
            assert_eq!(
                input(b"Keyboard: X\r\n".repeat(14)),
                [Source::Loaded, Source::Absent]
            );
            let mut dos = b"Keyboard: M\n".repeat(13);
            dos.extend_from_slice(b"Keyboard: Z\x1aKeyboard: R");
            assert_eq!(input(dos), [Source::Loaded, Source::Absent]);
            assert_eq!(r.u32(TABLE + 13 * 8 + 4), 90);
            let mut long = b"?".repeat(300);
            long.push(10);
            long.extend_from_slice(&b"Keyboard: P\n".repeat(27));
            assert_eq!(input(long), [Source::Invalid, Source::Loaded]);
            assert_eq!(r.u32(TABLE + 4), 38);
            assert_eq!(r.u32(TABLE + 16 * 8 + 4), 80);
            let mut fault = file(b"Keyboard: K\n".repeat(28));
            fault.fault = 20 * 12;
            assert_eq!(load(r, Some(fault)), [Source::Loaded, Source::ReadError]);
            assert_eq!(input(b"x".repeat(40000)), [Source::ReadError; 2]);
            assert_eq!(
                input(b"Keyboard: A\n".repeat(2)),
                [Source::Incomplete, Source::Absent]
            );
            assert_eq!(load(r, None::<Bytes>), [Source::Missing; 2]);
            assert_eq!(Source::Missing.name(), "missing");
        });
    }
}
