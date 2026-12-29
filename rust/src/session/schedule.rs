//! Commands from an explicit --probe invocation. These are separate from
//! a player's .fcr input stream. A menu command waits for elapsed time.
//! A gameplay command must arrive on its numbered input sample.
#![forbid(unsafe_code)]
use alloc::vec::Vec;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct Event {
    pub at: u32,
    pub key: u32,
    pub state: u32,
    pub scan: u32,
}

#[derive(Default)]
pub struct Schedule {
    next: usize,
    events: Vec<Event>,
}

fn hex(field: &str) -> Option<u32> {
    let n = field
        .strip_prefix("0x")
        .or_else(|| field.strip_prefix("0X"))
        .unwrap_or(field);
    u32::from_str_radix(n, 16).ok()
}

impl Schedule {
    pub fn parse(source: &str, samples: bool) -> Option<Self> {
        let mut events = Vec::new();
        for row in source.split_terminator(',') {
            let mut fields = row.split(':');
            let at = fields.next()?.parse().ok()?;
            let key = hex(fields.next()?)?;
            let state = fields.next()?.parse().ok()?;
            let scan = match fields.next() {
                Some(s) => hex(s)?,
                None if !samples => 0,
                None => return None,
            };
            if fields.next().is_some() {
                return None;
            }
            if samples
                && (at == 0
                    || key >= 256
                    || state > 1
                    || events.last().is_some_and(|last: &Event| last.at > at))
            {
                return None;
            }
            events.push(Event {
                at,
                key,
                state,
                scan,
            });
            if !samples && events.len() == 1024 {
                break;
            }
        }
        Some(Self { next: 0, events })
    }

    pub fn due(&mut self, now: u32) -> Option<Event> {
        let cmd = *self.events.get(self.next)?;
        if now < cmd.at {
            return None;
        }
        self.next += 1;
        Some(cmd)
    }
}

/// Select the canonical physical key for the subset accepted by --probe.
/// Prefer Return over keypad Enter. Both have the same legacy binding.
pub fn scan_code(key: u32) -> Option<crate::input::scan::Scan> {
    use crate::input::scan::Scan;
    if !matches!(key,8|9|13|27|32..=34|37..=40|46|65..=90|0x77|0x7a|0x7b) {
        return None;
    }
    (Scan::A.0..=Scan::UP.0)
        .map(Scan)
        .find(|s| u32::from(s.binding()) == key)
}

#[cfg(test)]
#[test]
fn window_keys_use_the_physical_input_bindings() {
    use crate::input::scan::Scan;
    assert_eq!(scan_code(13), Some(Scan::RETURN));
    assert_eq!(scan_code(0x26), Some(Scan::UP));
    assert_eq!(scan_code(0x7b), Some(Scan::F12));
    assert_eq!(scan_code(0x100), None);
    assert_eq!(scan_code(0x109), None);
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn menu_coordinates_and_keys_are_delivered_in_order() {
        let mut keys = Schedule::parse("8:100:480:10a,8:1:1,12:1:0,", false).unwrap();
        assert_eq!(keys.due(7), None);
        assert_eq!(
            keys.due(10),
            Some(Event {
                at: 8,
                key: 256,
                state: 480,
                scan: 266
            })
        );
        assert_eq!(keys.due(10).unwrap().state, 1);
        assert_eq!(keys.due(11), None);
        assert_eq!(keys.due(12).unwrap().state, 0);
        assert_eq!(keys.due(20), None);
    }
    #[test]
    fn command_stream_has_stricter_sample_rules() {
        for bad in [
            "1:20:0",
            "1:20:2:1",
            "1:100:1:2",
            "0:20:0:1",
            "2:20:1:1,1:20:0:1",
            "1:a:1:f:3",
            "not an event",
        ] {
            assert!(Schedule::parse(bad, true).is_none());
        }
        let mut sample = Schedule::parse("1:0X26:1:48,1:41:1:1E,3:26:0:48", true).unwrap();
        assert_eq!(sample.due(1).unwrap().key, 0x26);
        assert_eq!(sample.due(1).unwrap().scan, 30);
        assert_eq!(sample.due(2), None);
        assert_eq!(sample.due(3).unwrap().key, 0x26);
    }
}
