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
    let (index, row) = v1::decode(bytes.get(..n)?.strip_suffix(b"\n")?)?;
    if *ordinal != index {
        return None;
    }
    *ordinal += 1;
    Some(row)
}

impl Cursor {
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
                    let next = Input::parse(row.fields)?;
                    return (next.tick == self.sample.tick + 1)
                        .then_some(next.clock.wrapping_sub(next.delta));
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
                    let sample = Input::parse(s)?;
                    if sample.tick != tick + 1 {
                        return None;
                    }
                    self.sample = sample;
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
                b'Z' => b'Z',
                _ => return None,
            };
            self.fields.save(s);
            return Some(kind);
        }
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
