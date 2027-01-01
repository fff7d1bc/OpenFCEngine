//! Only inputs and explicit commands steer playback. A requested command may
//! have observations before it. Return those to the caller in file order
//! without consuming the command or holding a borrow across an engine call.
use super::{
    LINE, Recording,
    v1::{self, Dialog, Input, Row},
};

#[repr(C)]
#[derive(Default)]
pub struct Cursor {
    pub rows: u32,
    pub sample: Input,
    pub value: u32,
    pub fields: Fields,
    pub live: Pending,
}

/// Evidence after the last published input. Opening another recording
/// resets it along with the cursor, even when the previous visit stopped
/// before consuming its final observation.
#[repr(C)]
pub struct Pending {
    pub tick: u32,
    pub position: [u8; 320],
    pub rng: [u8; 48],
}

impl Default for Pending {
    fn default() -> Self {
        Self {
            tick: 0,
            position: [0; 320],
            rng: [0; 48],
        }
    }
}

impl Pending {
    fn differs(&mut self, tick: u32, saved: &str) -> bool {
        if self.tick == 0 || self.tick != tick {
            return false;
        }
        self.tick = 0;
        // Early recordings lack the two stream digests or team ownership.
        // Actor storage can be reused and presentation choices can differ.
        // Only compare the two stable pieces that both builds publish.
        let (Some((position, _)), Some(rng)) = (saved.split_once(" actors="), saved.find(" rng1="))
        else {
            return false;
        };
        if !position.contains(" owners=") || !saved[rng..].contains(" rng2=") {
            return false;
        }
        fn body(field: &[u8]) -> &[u8] {
            field.split(|b| *b == 0).next().unwrap_or_default()
        }
        position.as_bytes() != body(&self.position)
            || !saved.as_bytes()[rng..].starts_with(body(&self.rng))
    }
}

#[repr(transparent)]
pub struct Fields([u8; LINE]);

impl Default for Fields {
    fn default() -> Self {
        Self([0; LINE])
    }
}

impl core::fmt::Display for Fields {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        f.write_str(self.text())
    }
}

impl Fields {
    pub(crate) fn text(&self) -> &str {
        // save() accepts only a validated row and reserves the terminator.
        core::ffi::CStr::from_bytes_until_nul(&self.0)
            .unwrap()
            .to_str()
            .unwrap()
    }

    fn save(&mut self, text: &str) {
        self.0[..text.len()].copy_from_slice(text.as_bytes());
        self.0[text.len()] = 0;
    }
}

fn one<'a>(
    ordinal: &mut u32,
    bytes: &'a mut [u8; LINE],
    read: &mut impl FnMut(&mut [u8]) -> Option<usize>,
) -> Option<Row<'a>> {
    let n = read(bytes)?;
    v1::decode_next(bytes.get(..n)?.strip_suffix(b"\n")?, ordinal)
}

impl Cursor {
    /// Only a menu clock can be consumed here. On a legacy dialog the
    /// caller rewinds one line, leaving the next command and ordinal intact.
    #[cfg(any(test, not(feature = "module-tests")))]
    pub(crate) fn menu_clock(
        &mut self,
        mut read: impl FnMut(&mut [u8]) -> Option<usize>,
    ) -> Option<Option<u32>> {
        let mut bytes = [0; LINE];
        let mut next = self.rows;
        let row = one(&mut next, &mut bytes, &mut read)?;
        if row.kind != b'E' || !v1::is_menu_clock(row.fields) {
            return Some(None);
        }
        let clock = v1::menu_clock(row.fields, self.sample.tick)?;
        self.rows = next;
        Some(Some(clock))
    }

    /// A legacy map close has no timestamp. The next sample gives the
    /// previous clock plus its delta (an estimate for a capped delta).
    /// A terminal map close uses the last known clock. Never peek at P.
    pub fn lookahead(&self, mut read: impl FnMut(&mut [u8]) -> Option<usize>) -> Option<u32> {
        let mut bytes = [0; LINE];
        let mut counter = self.rows;
        loop {
            let row = one(&mut counter, &mut bytes, &mut read)?;
            match row.kind {
                b'Z' => return Some(self.sample.clock),
                b'T' => {
                    let next = Input::parse_next(row.fields, self.sample.tick)?;
                    return Some(next.clock.wrapping_sub(next.delta));
                }
                _ => (),
            }
        }
    }

    pub fn advance(
        &mut self,
        record: &mut Recording,
        wanted: u8,
        mut read: impl FnMut(&mut [u8]) -> Option<usize>,
    ) -> Option<u8> {
        let tick = self.sample.tick;
        let mut buf = [0; LINE];
        loop {
            let row = one(&mut self.rows, &mut buf, &mut read)?;
            let s = row.fields;
            // Small caller tests inspect the writer even without a header.
            #[cfg(feature = "module-tests")]
            if wanted == 0 {
                self.fields.save(s);
                return Some(row.kind);
            }
            let kind = match row.kind {
                b'B' | b'F' => continue,
                b'P' if self.live.differs(tick, s) => b'P',
                b'P' => continue,
                b'E' if s.contains(" kind=map-clock") && wanted == b'R' => {
                    self.value = v1::map_clock(s, tick)?;
                    b'R'
                }
                b'E' if s.contains(" kind=map-clock") => return None,
                b'E' if v1::is_menu_clock(s) => return None,
                b'E' if s.contains(" kind=bookmark") => {
                    v1::note(s, tick)?;
                    b'E'
                }
                b'E' if s.split_once(" kind=").is_some_and(|(_, v)| v == "mark") => b'M',
                b'E' => continue,
                b'A' if wanted == b'D' || (wanted == b'Z' && record.close_in_pause != 0) => {
                    self.value = v1::assist(s, tick)?;
                    b'A'
                }
                command if command != wanted => return None,
                b'H' if self.rows == 1 => b'H',
                b'S' => {
                    self.value = v1::seed(s)?;
                    b'S'
                }
                b'T' => {
                    self.sample = Input::parse_next(s, tick)?;
                    b'T'
                }
                b'D' => {
                    match v1::dialog(s, tick)? {
                        Dialog::Leave => self.value = 1,
                        Dialog::Resume(settings) => {
                            if let Some(pair) = settings {
                                record.cameras = pair
                            }
                            self.value = 0;
                        }
                    }
                    b'D'
                }
                // The listener checks the pilot against the current slot.
                b'K' => b'K',
                b'Z' => b'Z',
                _ => return None,
            };
            self.fields.save(s);
            return Some(kind);
        }
    }

    #[cfg(any(test, not(feature = "module-tests")))]
    pub(crate) fn shortcut(&self, player: u32) -> Option<u32> {
        let (slot, digits) = v1::shortcut(self.fields.text(), self.sample.tick)?;
        (u32::from(slot) == player).then_some(digits)
    }
}

#[cfg(test)]
mod checks {
    use super::*;
    use crate::file_crc::crc32;
    fn rows(items: &[&str]) -> impl FnMut(&mut [u8]) -> Option<usize> {
        let mut rows = items.iter().enumerate();
        move |buf| {
            let (n, s) = rows.next()?;
            let body = format!("{} n={n} {}", &s[..1], &s[2..]);
            let line = format!("{:08x} {body}\n", crc32(body.as_bytes()));
            buf[..line.len()].copy_from_slice(line.as_bytes());
            Some(line.len())
        }
    }

    #[test]
    fn shortcut_is_required_before_dialog_and_consumes_prior_observations_in_order() {
        let mut r = Recording::empty();
        let mut c = Cursor::default();
        let data = [
            "T tick=1 clock=13 delta=8 a=0 b=0 other=16",
            "P tick=1 owners=0 actors=05 rng1=0 rng2=1",
            "E tick=1 kind=mark",
            "K tick=1 player=1 code=0000004e",
            "A tick=1 action=2",
            "D tick=1 action=leave",
            "Z tick=1 reason=leave",
        ];
        let mut src = rows(&data);
        assert_eq!(c.advance(&mut r, b'T', &mut src), Some(b'T'));
        c.live.tick = 1;
        for observation in *b"PMK" {
            assert_eq!(c.advance(&mut r, b'K', &mut src), Some(observation));
        }
        assert_eq!(c.shortcut(1), Some(0x4e));
        assert_eq!(c.shortcut(0), None);
        assert_eq!(c.advance(&mut r, b'D', &mut src), Some(b'A'));
        assert_eq!(c.value, 2);
        assert_eq!(c.advance(&mut r, b'D', &mut src), Some(b'D'));
        assert_eq!(c.advance(&mut r, b'Z', &mut src), Some(b'Z'));
        for wanted in *b"TDZ" {
            let mut cursor = Cursor::default();
            let missed = [data[0], data[3]];
            let mut src = rows(&missed);
            assert_eq!(cursor.advance(&mut r, b'T', &mut src), Some(b'T'));
            assert_eq!(cursor.advance(&mut r, wanted, src), None);
        }
    }

    #[test]
    fn optional_menu_clock_preserves_the_next_command_and_camera_choices() {
        let mut r = Recording::empty();
        let mut c = Cursor::default();
        let data = [
            "T tick=1 clock=13 delta=8 a=0 b=0 other=16",
            "E tick=1 kind=map-clock clock=8",
            "D tick=1 action=resume cameras=007f010007110004",
            "E tick=1 kind=menu-clock clock=0",
            "T tick=2 clock=10 delta=10 a=0 b=1 other=30",
            "D tick=2 action=leave",
            "E tick=2 kind=menu-clock clock=4294967295",
            "Z tick=2 reason=leave",
        ];
        let mut src = rows(&data);
        for kind in *b"TRD" {
            assert_eq!(c.advance(&mut r, kind, &mut src), Some(kind));
        }
        assert_eq!(c.menu_clock(&mut src), Some(Some(0)));
        assert_eq!(c.sample.clock, 13);
        assert_eq!(r.cameras[1].cycle, 17);
        assert_eq!(c.advance(&mut r, b'T', &mut src), Some(b'T'));
        assert_eq!(c.advance(&mut r, b'D', &mut src), Some(b'D'));
        assert_eq!(c.value, 1);
        assert_eq!(c.menu_clock(&mut src), Some(Some(u32::MAX)));
        assert_eq!(c.advance(&mut r, b'Z', &mut src), Some(b'Z'));

        let mut legacy = Cursor::default();
        legacy.sample.tick = 1;
        let next = [data[4]];
        assert_eq!(legacy.menu_clock(rows(&next)), Some(None));
        assert_eq!(legacy.rows, 0);
        assert_eq!(legacy.menu_clock(rows(&[data[6]])), None);
        assert_eq!(legacy.rows, 0);
        assert_eq!(legacy.advance(&mut r, b'T', rows(&next)), Some(b'T'));
        assert_eq!(legacy.sample.tick, 2);
    }

    #[test]
    fn a_skipped_tick_fails_both_lookahead_and_playback_without_installing_input() {
        let mut cursor = Cursor::default();
        let mut recording = Recording::empty();
        let gap = ["T tick=2 clock=76 delta=11 a=1 b=2 other=17"];
        assert_eq!(cursor.lookahead(rows(&gap)), None);
        assert_eq!(cursor.rows, 0);
        assert_eq!(cursor.advance(&mut recording, b'T', rows(&gap)), None);
        assert_eq!(cursor.rows, 1);
        assert_eq!(cursor.sample, Input::default());
    }

    #[test]
    fn zero_clock_wrap_and_legacy_map_lookahead() {
        let mut cursor = Cursor::default();
        let data = [
            "P tick=0 clock=75",
            "E tick=0 kind=mark",
            "T tick=1 clock=2 delta=8 a=1 b=2 other=3",
        ];
        assert_eq!(cursor.lookahead(rows(&data)), Some(u32::MAX - 5));
        assert_eq!(cursor.rows, 0);
        let mut r = Recording::empty();
        let mut src = rows(&data);
        for kind in *b"MT" {
            assert_eq!(cursor.advance(&mut r, b'T', &mut src), Some(kind));
        }
        assert_eq!(cursor.sample.actions, [1, 2]);
        assert_eq!(cursor.sample.other, 3);
        assert_eq!(cursor.sample.tick, 1);
    }
    #[test]
    fn only_a_matching_sample_consumes_pending_evidence() {
        let mut c = Cursor::default();
        c.live.tick = 7;
        let s = "tick=7 owners=0 actors=05 rng1=0 rng2=1";
        assert!(!c.live.differs(6, s));
        assert_eq!(c.live.tick, 7);
        assert!(c.live.differs(7, s));
        assert!(!c.live.differs(7, s));
        c.live.tick = 8;
        let next = Cursor::default();
        assert_eq!(next.live.tick, 0);
        assert!(!c.live.differs(8, "tick=8 phase=4"));
        assert_eq!(c.live.tick, 0);
    }

    #[test]
    fn checks_order_before_publishing_assistance_or_camera_changes() {
        let mut r = Recording::empty();
        let mut c = Cursor::default();
        let data = [
            "S seed=4294967295",
            "B blocks=1",
            "F tick=0",
            "A tick=0 action=10",
            "D tick=00 action=resume cameras=007f010007110004",
            "Z tick=1 reason=exit",
        ];
        let mut src = rows(&data);
        assert_eq!(c.advance(&mut r, b'S', &mut src), Some(b'S'));
        assert_eq!(c.value, u32::MAX);
        assert_eq!(c.advance(&mut r, b'D', &mut src), Some(b'A'));
        assert_eq!(c.value, 10);
        assert_eq!(r.cameras[1].cycle, 127);
        assert_eq!(c.advance(&mut r, b'D', &mut src), Some(b'D'));
        assert_eq!(r.cameras[1].cycle, 17);
        assert_eq!(c.advance(&mut r, b'T', src), None);
    }
}
